#!/usr/bin/env python3
"""MercuriuSearch: pagine del sito, ordini, resi, rimborsi e fatture.

Avvio, dalla cartella del sito:

    python3 server.py

Ascolta su http://localhost:8765/. La radice è index.html.
Iscrizioni, ordini, resi e fatture finiscono in data/*.json, che non viene servito.
Il numero della carta non viene accettato e nessun pagamento parte.
"""

import json
import os
import random
import re
import threading
import time
from collections import defaultdict, deque
from datetime import datetime, timedelta, timezone
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlparse

ROOT = Path(__file__).resolve().parent
DATA_FILE = ROOT / "data" / "iscrizioni.json"
ORDERS_FILE = ROOT / "data" / "ordini.json"
HOST = "0.0.0.0"
PORT = 8765
MAX_BODY = 4096
COMMERCE_BODY = 48000
MAX_SIGNUPS = 5000
MAX_ORDERS = 5000
RATE_LIMIT = 5
COMMERCE_RATE = 30
RATE_WINDOW_SEC = 60
STANDARD_SHIPPING = 8
EXPRESS_SHIPPING = 18
FREE_SHIPPING_FROM = 180
RETURN_DAYS = 14
WARRANTY_DAYS = 730
EMAIL_RE = re.compile(r"^[^@\s]+@[^@\s]+\.[^@\s]+$")
ORDER_ID_RE = re.compile(r"^MS-\d{5}$")
CF_RE = re.compile(r"^[A-Z0-9]{16}$")
PIVA_RE = re.compile(r"^\d{11}$")
SDI_RE = re.compile(r"^[A-Z0-9]{7}$")
IBAN_RE = re.compile(r"^[A-Z]{2}\d{2}[A-Z0-9]{11,30}$")
PUBLIC_HOSTS = {"mercuriusearch.apps.grok.bot"}
NON_RETURNABLE = {"Valerio Moda"}
PAY_LABELS = {
    "contrassegno": "Contrassegno",
    "carta": "Carta, senza addebito",
    "bonifico": "Bonifico",
}
SHIP_LABELS = {"standard": "Standard", "express": "Express"}
STATUS_LABELS = {
    "registrato": "Registrato",
    "reso_richiesto": "Reso richiesto",
    "rimborso_in_attesa": "Rimborso in attesa del pacco",
}
MOTIVI = {"cambio", "taglia", "colore", "difetto", "errato", "altro"}
MOTIVO_LABELS = {
    "cambio": "Cambio idea",
    "taglia": "Taglia",
    "colore": "Colore",
    "difetto": "Difetto",
    "errato": "Articolo errato",
    "altro": "Altro",
}
LOCK = threading.Lock()
RATE_LOCK = threading.Lock()
RATE_HITS: dict[str, deque] = defaultdict(deque)
CATALOG_CACHE = None


class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(ROOT), **kwargs)

    def do_GET(self):
        if self._blocked():
            self.send_error(404)
            return
        super().do_GET()

    def do_HEAD(self):
        if self._blocked():
            self.send_error(404)
            return
        super().do_HEAD()

    def do_POST(self):
        path = unquote(urlparse(self.path).path).rstrip("/") or "/"
        routes = {
            "/api/iscrizioni": self._signup,
            "/api/ordini": self._create_order,
            "/api/ordini/stato": self._order_status,
            "/api/ordini/elenco": self._order_list,
            "/api/resi": self._create_return,
            "/api/rimborsi": self._refund_status,
            "/api/fatture": self._save_invoice,
        }
        handler = routes.get(path)
        if handler is None:
            self.send_error(404)
            return
        if not self._same_origin():
            self._json(403, {"ok": False, "error": "Origine non consentita."})
            return
        limit = RATE_LIMIT if path == "/api/iscrizioni" else COMMERCE_RATE
        if self._rate_limited(self._client_id() + path, limit):
            self._json(429, {"ok": False, "error": "Troppe richieste. Riprova tra poco."})
            return
        if path == "/api/iscrizioni":
            self._signup()
            return
        payload, error = self._json_body()
        if error:
            self._json(400, {"ok": False, "error": error})
            return
        handler(payload)

    def _signup(self, payload=None):
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            self._json(400, {"ok": False, "error": "Richiesta non valida."})
            return
        if length <= 0 or length > MAX_BODY:
            self._json(400, {"ok": False, "error": "Richiesta non valida."})
            return
        raw = self.rfile.read(length)
        email = self._email_from(raw)
        if email is None:
            self._json(400, {"ok": False, "error": "Richiesta non valida."})
            return
        if not EMAIL_RE.match(email) or len(email) > 254:
            self._json(400, {"ok": False, "error": "Inserisci un'email valida."})
            return
        try:
            already = store_signup(email)
        except SignupCapError:
            self._json(503, {"ok": False, "error": "Iscrizioni temporaneamente chiuse."})
            return
        if already:
            message = "Questa email è già iscritta. Ti avvisiamo sui nuovi capi e sugli aggiornamenti."
        else:
            message = "Iscrizione registrata. Ti avvisiamo sui nuovi capi e sugli aggiornamenti."
        self._json(200, {"ok": True, "already": already, "email": email, "message": message})

    def _create_order(self, payload):
        if "cvc" in payload or "carta" in payload or "pan" in payload:
            self._json(400, {"ok": False, "error": "Non inviare il numero della carta."})
            return
        try:
            order = build_order(payload)
            saved = save_order(order)
        except CommerceError as exc:
            self._json(exc.status, {"ok": False, "error": str(exc)})
            return
        self._json(200, {"ok": True, "message": "Ordine registrato sul negozio. Nessun pagamento è stato addebitato.", "order": public_order(saved)})

    def _order_status(self, payload):
        order, error = lookup_order(payload)
        if error:
            self._json(error[0], {"ok": False, "error": error[1]})
            return
        self._json(200, {"ok": True, "order": public_order(order)})

    def _order_list(self, payload):
        email = clean(payload.get("email"), 254).lower()
        if not EMAIL_RE.match(email):
            self._json(400, {"ok": False, "error": "Inserisci un'email valida."})
            return
        with LOCK:
            rows = load_orders()
        found = [brief_order(row) for row in rows if str(row.get("customer", {}).get("email", "")).lower() == email]
        self._json(200, {"ok": True, "orders": found})

    def _create_return(self, payload):
        try:
            result = open_return(payload)
        except CommerceError as exc:
            self._json(exc.status, {"ok": False, "error": str(exc)})
            return
        self._json(200, {"ok": True, "message": "Richiesta di reso registrata.", "return": result["return"], "refund": result["refund"], "order": public_order(result["order"])})

    def _refund_status(self, payload):
        order, error = lookup_order(payload)
        if error:
            self._json(error[0], {"ok": False, "error": error[1]})
            return
        refund = public_refund(order.get("refund"))
        if refund is None:
            self._json(200, {"ok": True, "refund": None, "message": "Nessun rimborso aperto. Il reso si chiede dalla pagina Resi."})
            return
        self._json(200, {"ok": True, "refund": refund, "orderId": order["id"]})

    def _save_invoice(self, payload):
        try:
            order, document = attach_invoice(payload)
        except CommerceError as exc:
            self._json(exc.status, {"ok": False, "error": str(exc)})
            return
        self._json(200, {"ok": True, "message": "Documento registrato.", "document": document, "order": public_order(order)})

    def _blocked(self):
        local = Path(self.translate_path(self.path)).resolve()
        try:
            rel = local.relative_to(ROOT)
        except ValueError:
            return True
        if not rel.parts:
            return False
        return rel.parts[0] in {"data", "mercurius-search"}

    def _request_host(self):
        host = (self.headers.get("Host") or "").split(",")[0].strip()
        if not host:
            return ""
        return host.split(":")[0].lower()

    def _allowed_hosts(self):
        hosts = set(PUBLIC_HOSTS)
        host = self._request_host()
        if host:
            hosts.add(host)
        extra = os.environ.get("PUBLIC_HOSTS", "")
        for item in extra.split(","):
            name = item.strip().split(":")[0].lower()
            if name:
                hosts.add(name)
        return hosts

    def _same_origin(self):
        """Accetta il POST della stessa pagina. Sul sito pubblicato il browser manda Sec-Fetch-Site."""
        site = (self.headers.get("Sec-Fetch-Site") or "").strip().lower()
        if site:
            return site in {"same-origin", "none"}
        origin = (self.headers.get("Origin") or "").strip()
        if not origin or origin.lower() == "null":
            return False
        hostname = (urlparse(origin).hostname or "").lower()
        return bool(hostname) and hostname in self._allowed_hosts()

    def _client_id(self):
        forwarded = self.headers.get("X-Forwarded-For", "")
        if forwarded:
            return forwarded.split(",")[0].strip() or self.client_address[0]
        return self.client_address[0]

    def _rate_limited(self, client_id, limit=RATE_LIMIT):
        now = time.monotonic()
        with RATE_LOCK:
            hits = RATE_HITS[client_id]
            while hits and now - hits[0] > RATE_WINDOW_SEC:
                hits.popleft()
            if len(hits) >= limit:
                return True
            hits.append(now)
            return False

    def _json_body(self):
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            return None, "Richiesta non valida."
        if length <= 0 or length > COMMERCE_BODY:
            return None, "Richiesta non valida."
        raw = self.rfile.read(length)
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError:
            return None, "Richiesta non valida."
        if "application/json" not in self.headers.get("Content-Type", ""):
            return None, "Richiesta non valida."
        try:
            payload = json.loads(text or "{}")
        except json.JSONDecodeError:
            return None, "Richiesta non valida."
        if not isinstance(payload, dict):
            return None, "Richiesta non valida."
        return payload, None

    def _email_from(self, raw):
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError:
            return None
        ctype = self.headers.get("Content-Type", "")
        if "application/json" in ctype:
            try:
                payload = json.loads(text or "{}")
            except json.JSONDecodeError:
                return None
            if not isinstance(payload, dict):
                return None
            return str(payload.get("email", "")).strip()
        return parse_qs(text).get("email", [""])[0].strip()

    def _json(self, status, payload):
        body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)


class SignupCapError(Exception):
    """Troppe iscrizioni memorizzate."""


def store_signup(email):
    """Salva l'email. Ritorna True se era già presente."""
    DATA_FILE.parent.mkdir(parents=True, exist_ok=True)
    with LOCK:
        rows = []
        if DATA_FILE.exists():
            try:
                loaded = json.loads(DATA_FILE.read_text(encoding="utf-8"))
                if isinstance(loaded, list):
                    rows = loaded
            except json.JSONDecodeError:
                rows = []
        now = datetime.now(timezone.utc).replace(microsecond=0).isoformat()
        for row in rows:
            if str(row.get("email", "")).lower() == email.lower():
                row["updatedAt"] = now
                _write_rows(rows)
                return True
        if len(rows) >= MAX_SIGNUPS:
            raise SignupCapError()
        rows.append({"email": email, "createdAt": now})
        _write_rows(rows)
        return False


def _write_rows(rows):
    blob = json.dumps(rows, indent=2, ensure_ascii=False) + "\n"
    tmp = DATA_FILE.with_suffix(".json.tmp")
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as handle:
        handle.write(blob)
    os.replace(tmp, DATA_FILE)
    os.chmod(DATA_FILE, 0o600)


class CommerceError(Exception):
    def __init__(self, message, status=400):
        super().__init__(message)
        self.status = status


def now_iso():
    return datetime.now(timezone.utc).replace(microsecond=0).isoformat()


def clean(value, limit):
    if not isinstance(value, str):
        return ""
    return " ".join(value.strip().split())[:limit]


def catalog():
    global CATALOG_CACHE
    if CATALOG_CACHE is None:
        text = (ROOT / "js" / "products.js").read_text(encoding="utf-8")
        found = {}
        for block in re.split(r"\n  \{", text):
            mid = re.search(r'id:\s*"([^"]+)"', block)
            mname = re.search(r'name:\s*"([^"]+)"', block)
            mprice = re.search(r"price:\s*(\d+)", block)
            mcat = re.search(r'category:\s*"([^"]+)"', block)
            if not (mid and mname and mprice and mcat):
                continue
            found[mid.group(1)] = {
                "name": mname.group(1),
                "price": int(mprice.group(1)),
                "category": mcat.group(1),
            }
        CATALOG_CACHE = found
    return CATALOG_CACHE


def load_orders():
    if not ORDERS_FILE.exists():
        return []
    try:
        loaded = json.loads(ORDERS_FILE.read_text(encoding="utf-8"))
    except json.JSONDecodeError:
        return []
    return loaded if isinstance(loaded, list) else []


def save_orders(rows):
    ORDERS_FILE.parent.mkdir(parents=True, exist_ok=True)
    blob = json.dumps(rows, indent=2, ensure_ascii=False) + "\n"
    tmp = ORDERS_FILE.with_suffix(".json.tmp")
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as handle:
        handle.write(blob)
    os.replace(tmp, ORDERS_FILE)
    os.chmod(ORDERS_FILE, 0o600)


def address_from(source, prefix=""):
    def pick(key):
        return clean(source.get(prefix + key), 80)

    address = {
        "indirizzo": pick("indirizzo"),
        "cap": pick("cap"),
        "citta": pick("citta"),
        "provincia": pick("provincia").upper(),
    }
    if len(address["indirizzo"]) < 5:
        raise CommerceError("Inserisci l'indirizzo.")
    if not re.fullmatch(r"\d{5}", address["cap"]):
        raise CommerceError("Il CAP ha 5 cifre.")
    if len(address["citta"]) < 2:
        raise CommerceError("Inserisci la città.")
    if not re.fullmatch(r"[A-Z]{2}", address["provincia"]):
        raise CommerceError("Usa la sigla della provincia, per esempio MI.")
    return address


def customer_from(payload):
    source = payload.get("customer")
    if not isinstance(source, dict):
        raise CommerceError("Mancano i dati di spedizione.")
    customer = {
        "nome": clean(source.get("nome"), 60),
        "cognome": clean(source.get("cognome"), 60),
        "email": clean(source.get("email"), 254),
        "telefono": clean(source.get("telefono"), 24),
        "note": clean(source.get("note"), 240),
    }
    if len(customer["nome"]) < 2 or len(customer["cognome"]) < 2:
        raise CommerceError("Inserisci nome e cognome.")
    if not EMAIL_RE.match(customer["email"]):
        raise CommerceError("Inserisci un'email valida.")
    if len(re.sub(r"\D", "", customer["telefono"])) < 6:
        raise CommerceError("Inserisci un telefono valido.")
    customer.update(address_from(source))
    return customer


def lines_from(payload):
    raw = payload.get("lines")
    if not isinstance(raw, list) or not raw or len(raw) > 20:
        raise CommerceError("Il carrello è vuoto o troppo lungo.")
    book = catalog()
    if not book:
        raise CommerceError("Catalogo non disponibile.", 503)
    merged = {}
    for item in raw:
        if not isinstance(item, dict):
            raise CommerceError("Riga ordine non valida.")
        product_id = clean(item.get("id"), 80)
        product = book.get(product_id)
        if product is None:
            raise CommerceError("Un capo non è più nel catalogo.")
        size = clean(item.get("size"), 16)
        color = clean(item.get("color"), 40)
        if not size:
            raise CommerceError("Manca la taglia.")
        try:
            qty = int(item.get("qty"))
        except (TypeError, ValueError):
            raise CommerceError("Quantità non valida.")
        if qty < 1 or qty > 5:
            raise CommerceError("La quantità va da 1 a 5.")
        key = (product_id, size, color)
        current = merged.get(key)
        if current:
            current["qty"] = min(5, current["qty"] + qty)
        else:
            merged[key] = {
                "id": product_id,
                "name": product["name"],
                "category": product["category"],
                "size": size,
                "color": color,
                "qty": qty,
                "price": product["price"],
            }
    return list(merged.values())


def shipping_cost(subtotal, method):
    if subtotal <= 0:
        return 0
    if method == "express":
        return EXPRESS_SHIPPING
    return 0 if subtotal >= FREE_SHIPPING_FROM else STANDARD_SHIPPING


def invoice_from(payload, billing):
    raw = payload.get("invoice") if isinstance(payload.get("invoice"), dict) else {}
    kind = clean(raw.get("tipo") or "ricevuta", 20)
    if kind not in {"ricevuta", "fattura"}:
        raise CommerceError("Tipo documento non valido.")
    document = {"tipo": kind, "requestedAt": now_iso()}
    if kind == "ricevuta":
        return document
    document.update({
        "ragione": clean(raw.get("ragione"), 80),
        "cf": clean(raw.get("cf"), 16).upper(),
        "piva": re.sub(r"\D", "", clean(raw.get("piva"), 16)),
        "sdi": clean(raw.get("sdi"), 7).upper(),
        "pec": clean(raw.get("pec"), 254),
        "billing": billing,
    })
    if len(document["ragione"]) < 2:
        raise CommerceError("Inserisci la ragione sociale.")
    if not CF_RE.match(document["cf"]) and not PIVA_RE.match(document["piva"]):
        raise CommerceError("Serve un codice fiscale di 16 caratteri o una partita IVA di 11 cifre.")
    if document["cf"] and not CF_RE.match(document["cf"]):
        raise CommerceError("Il codice fiscale ha 16 caratteri.")
    if document["piva"] and not PIVA_RE.match(document["piva"]):
        raise CommerceError("La partita IVA ha 11 cifre.")
    sdi_ok = bool(document["sdi"]) and SDI_RE.match(document["sdi"])
    pec_ok = bool(document["pec"]) and EMAIL_RE.match(document["pec"])
    if document["sdi"] and not sdi_ok:
        raise CommerceError("Il codice SDI ha 7 caratteri.")
    if not sdi_ok and not pec_ok:
        raise CommerceError("Inserisci il codice SDI o una PEC.")
    return document


def build_order(payload):
    if payload.get("termini") is not True or payload.get("privacy") is not True:
        raise CommerceError("Accetta termini e privacy per registrare l'ordine.")
    customer = customer_from(payload)
    method = clean(payload.get("paymentMethod"), 20)
    shipping_method = clean(payload.get("shippingMethod"), 20) or "standard"
    if method not in PAY_LABELS:
        raise CommerceError("Scegli un metodo di pagamento.")
    if shipping_method not in SHIP_LABELS:
        raise CommerceError("Scegli un tipo di spedizione.")
    lines = lines_from(payload)
    subtotal = sum(line["price"] * line["qty"] for line in lines)
    shipping = shipping_cost(subtotal, shipping_method)
    billing = customer
    if payload.get("billingDifferent") is True:
        source = payload.get("billing") if isinstance(payload.get("billing"), dict) else {}
        billing = address_from(source)
    last4 = re.sub(r"\D", "", clean(payload.get("cardLast4"), 4))
    if method == "carta" and last4 and len(last4) != 4:
        raise CommerceError("Le ultime quattro cifre non sono valide.")
    return {
        "id": "",
        "createdAt": now_iso(),
        "status": "registrato",
        "customer": customer,
        "billing": billing,
        "paymentMethod": method,
        "cardLast4": last4 if method == "carta" else "",
        "shippingMethod": shipping_method,
        "lines": lines,
        "subtotal": subtotal,
        "shipping": shipping,
        "total": subtotal + shipping,
        "invoice": invoice_from(payload, billing),
        "returns": [],
        "refund": None,
    }


def save_order(order):
    with LOCK:
        rows = load_orders()
        if len(rows) >= MAX_ORDERS:
            raise CommerceError("Ordini temporaneamente chiusi.", 503)
        taken = {row.get("id") for row in rows}
        order_id = ""
        for _ in range(30):
            candidate = f"MS-{random.randint(10000, 99999)}"
            if candidate not in taken:
                order_id = candidate
                break
        if not order_id:
            raise CommerceError("Numero ordine non disponibile.", 503)
        order["id"] = order_id
        rows.append(order)
        save_orders(rows)
        return order


def lookup_order(payload):
    order_id = clean(payload.get("id"), 16).upper()
    email = clean(payload.get("email"), 254).lower()
    if not ORDER_ID_RE.match(order_id):
        return None, (400, "Il numero ordine è nel formato MS-12345.")
    if not EMAIL_RE.match(email):
        return None, (400, "Inserisci l'email dell'ordine.")
    with LOCK:
        rows = load_orders()
    for row in rows:
        if row.get("id") == order_id and str(row.get("customer", {}).get("email", "")).lower() == email:
            return row, None
    return None, (404, "Ordine non trovato con questa email.")


def line_key(line):
    return (line.get("id"), line.get("size"), line.get("color") or "")


def returned_qty(order):
    counts = {}
    for request in order.get("returns") or []:
        for item in request.get("items") or []:
            key = line_key(item)
            counts[key] = counts.get(key, 0) + int(item.get("qty") or 0)
    return counts


def public_refund(refund):
    if not isinstance(refund, dict):
        return None
    return {
        "status": refund.get("status"),
        "statusLabel": refund.get("statusLabel") or "In attesa del pacco",
        "amount": refund.get("amount") or 0,
        "method": refund.get("method"),
        "methodLabel": PAY_LABELS.get(refund.get("method"), ""),
        "ibanLast4": refund.get("ibanLast4") or "",
        "auth": refund.get("auth") or "",
        "motivo": refund.get("motivo") or "",
        "motivoLabel": MOTIVO_LABELS.get(refund.get("motivo"), ""),
        "createdAt": refund.get("createdAt"),
        "note": refund.get("note") or "",
    }


def public_order(order):
    invoice = order.get("invoice") or {"tipo": "ricevuta"}
    return {
        "id": order["id"],
        "createdAt": order["createdAt"],
        "status": order["status"],
        "statusLabel": STATUS_LABELS.get(order["status"], order["status"]),
        "customer": order["customer"],
        "paymentMethod": order["paymentMethod"],
        "paymentLabel": PAY_LABELS.get(order["paymentMethod"], order["paymentMethod"]),
        "cardLast4": order.get("cardLast4") or "",
        "shippingMethod": order["shippingMethod"],
        "shippingLabel": SHIP_LABELS.get(order["shippingMethod"], order["shippingMethod"]),
        "lines": [
            {
                "id": line["id"],
                "name": line["name"],
                "category": line["category"],
                "size": line["size"],
                "color": line.get("color") or "",
                "qty": line["qty"],
                "price": line["price"],
            }
            for line in order["lines"]
        ],
        "subtotal": order["subtotal"],
        "shipping": order["shipping"],
        "total": order["total"],
        "invoice": {
            "tipo": invoice.get("tipo") or "ricevuta",
            "numero": f"{'FT' if invoice.get('tipo') == 'fattura' else 'RC'}-{order['id']}",
        },
        "returns": [
            {"auth": item.get("auth"), "createdAt": item.get("createdAt"), "motivo": item.get("motivo")}
            for item in order.get("returns") or []
        ],
        "refund": public_refund(order.get("refund")),
        "tracking": "Nessun corriere assegnato. L'ordine è registrato; la carta non viene addebitata e il pacco non parte da solo.",
    }


def brief_order(order):
    return {
        "id": order.get("id"),
        "createdAt": order.get("createdAt"),
        "status": order.get("status"),
        "statusLabel": STATUS_LABELS.get(order.get("status"), ""),
        "total": order.get("total"),
    }


def open_return(payload):
    order, error = lookup_order(payload)
    if error:
        raise CommerceError(error[1], error[0])
    motivo = clean(payload.get("motivo"), 20)
    if motivo not in MOTIVI:
        raise CommerceError("Scegli il motivo del reso.")
    created = datetime.fromisoformat(order["createdAt"])
    limit_days = WARRANTY_DAYS if motivo == "difetto" else RETURN_DAYS
    if datetime.now(timezone.utc) - created > timedelta(days=limit_days):
        raise CommerceError("Il tempo per questa richiesta è scaduto.")
    raw_items = payload.get("items")
    if not isinstance(raw_items, list) or not raw_items:
        raise CommerceError("Seleziona almeno un capo.")
    already = returned_qty(order)
    ordered = {line_key(line): line for line in order["lines"]}
    chosen = []
    for item in raw_items:
        if not isinstance(item, dict):
            raise CommerceError("Riga reso non valida.")
        key = (clean(item.get("id"), 80), clean(item.get("size"), 16), clean(item.get("color"), 40))
        line = ordered.get(key)
        if line is None:
            raise CommerceError("Un capo non è in questo ordine.")
        try:
            qty = int(item.get("qty"))
        except (TypeError, ValueError):
            raise CommerceError("Quantità non valida.")
        left = line["qty"] - already.get(key, 0)
        if qty < 1 or qty > left:
            raise CommerceError(f"Quantità non disponibile per {line['name']}.")
        if line["category"] in NON_RETURNABLE and motivo != "difetto":
            raise CommerceError(f"{line['name']} è su misura: il recesso non si applica. Resta la garanzia per i difetti.")
        if line["category"] == "Vestiti da sposa" and payload.get("modificato") is True and motivo != "difetto":
            raise CommerceError("Un abito da sposa modificato non torna indietro, salvo difetto.")
        if line["category"] == "Profumi" and motivo != "difetto" and payload.get("sigillo") is not True:
            raise CommerceError("I profumi tornano solo con il sigillo chiuso, salvo difetto.")
        chosen.append({**line, "qty": qty})
    needs_iban = order["paymentMethod"] in {"contrassegno", "bonifico"}
    iban = re.sub(r"\s+", "", clean(payload.get("iban"), 42)).upper()
    if needs_iban and not IBAN_RE.match(iban):
        raise CommerceError("Per contrassegno e bonifico serve l'IBAN su cui rimborsare.")
    amount = sum(line["price"] * line["qty"] for line in chosen)
    returned_after = dict(already)
    for item in chosen:
        key = line_key(item)
        returned_after[key] = returned_after.get(key, 0) + item["qty"]
    full = all(returned_after.get(line_key(line), 0) >= line["qty"] for line in order["lines"])
    if full:
        amount += order["shipping"]
    auth = f"RS-{random.randint(10000, 99999)}"
    record = {
        "auth": auth,
        "createdAt": now_iso(),
        "motivo": motivo,
        "note": clean(payload.get("note"), 240),
        "items": [
            {"id": line["id"], "name": line["name"], "size": line["size"], "color": line.get("color") or "", "qty": line["qty"], "price": line["price"]}
            for line in chosen
        ],
    }
    previous = order.get("refund") if isinstance(order.get("refund"), dict) else None
    previous_amount = previous.get("amount") if previous else 0
    note = "Il rimborso usa lo stesso metodo, dopo il controllo del pacco."
    if motivo == "difetto":
        note = "Se il difetto è confermato, il reso viaggia a carico del negozio e il rimborso usa lo stesso metodo."
    if order["paymentMethod"] == "carta":
        note += " Su questo sito la carta non è stata addebitata: non c'è uno storno da inviare al circuito."
    refund = {
        "status": "in_attesa_pacco",
        "statusLabel": "In attesa del pacco",
        "amount": previous_amount + amount,
        "method": order["paymentMethod"],
        "iban": iban if needs_iban else (previous.get("iban") if previous else ""),
        "ibanLast4": (iban[-4:] if needs_iban else (previous.get("ibanLast4") if previous else "")),
        "auth": auth,
        "motivo": motivo,
        "createdAt": now_iso(),
        "note": note,
    }
    with LOCK:
        rows = load_orders()
        current = None
        for row in rows:
            if row.get("id") == order["id"] and str(row.get("customer", {}).get("email", "")).lower() == order["customer"]["email"].lower():
                current = row
                break
        if current is None:
            raise CommerceError("Ordine non trovato con questa email.", 404)
        current.setdefault("returns", []).append(record)
        current["refund"] = refund
        current["status"] = "rimborso_in_attesa" if full else "reso_richiesto"
        save_orders(rows)
        return {"order": current, "return": record, "refund": public_refund(refund)}


def document_for(order):
    invoice = order.get("invoice") or {"tipo": "ricevuta"}
    kind = invoice.get("tipo") or "ricevuta"
    billing = invoice.get("billing") or {
        "indirizzo": order["customer"]["indirizzo"],
        "cap": order["customer"]["cap"],
        "citta": order["customer"]["citta"],
        "provincia": order["customer"]["provincia"],
    }
    return {
        "numero": f"{'FT' if kind == 'fattura' else 'RC'}-{order['id']}",
        "tipo": kind,
        "tipoLabel": "Richiesta fattura" if kind == "fattura" else "Ricevuta d'ordine",
        "data": invoice.get("requestedAt") or order["createdAt"],
        "venditore": {
            "nome": "MercuriuSearch",
            "email": "smlbresciani@gmail.com",
            "telefono": "+39 333 619 6356",
        },
        "cliente": {
            "nome": order["customer"]["nome"],
            "cognome": order["customer"]["cognome"],
            "email": order["customer"]["email"],
            "ragione": invoice.get("ragione") or "",
            "cf": invoice.get("cf") or "",
            "piva": invoice.get("piva") or "",
            "sdi": invoice.get("sdi") or "",
            "pec": invoice.get("pec") or "",
            **billing,
        },
        "lines": order["lines"],
        "subtotal": order["subtotal"],
        "shipping": order["shipping"],
        "total": order["total"],
        "paymentLabel": PAY_LABELS.get(order["paymentMethod"], ""),
        "nota": "Documento d'ordine da stampare. Non è una fattura elettronica inviata allo SDI: sul sito non è pubblicata una partita IVA del venditore. Nessun pagamento risulta addebitato.",
    }


def attach_invoice(payload):
    order, error = lookup_order(payload)
    if error:
        raise CommerceError(error[1], error[0])
    billing = {
        "indirizzo": order["customer"]["indirizzo"],
        "cap": order["customer"]["cap"],
        "citta": order["customer"]["citta"],
        "provincia": order["customer"]["provincia"],
    }
    if payload.get("billingDifferent") is True:
        source = payload.get("billing") if isinstance(payload.get("billing"), dict) else {}
        billing = address_from(source)
    invoice = invoice_from(payload, billing)
    with LOCK:
        rows = load_orders()
        current = None
        for row in rows:
            if row.get("id") == order["id"]:
                current = row
                break
        if current is None:
            raise CommerceError("Ordine non trovato con questa email.", 404)
        current["invoice"] = invoice
        save_orders(rows)
        return current, document_for(current)


def main():
    server = ThreadingHTTPServer((HOST, PORT), Handler)
    print(f"MercuriuSearch su http://localhost:{PORT}/", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nServer fermato.", flush=True)
    finally:
        server.shutdown()
        server.server_close()


if __name__ == "__main__":
    main()
