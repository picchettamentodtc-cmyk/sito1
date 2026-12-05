import { LegalDocument } from "@/components/LegalDocument";
import Link from "next/link";

export const metadata = {
  title: "Cookie",
  description:
    "Cookie e memoria locale usati da MerciusSearch per carrello e ordine dimostrativo.",
};

export default function CookiePage() {
  return (
    <main className="page">
      <div className="wrap">
        <LegalDocument eyebrow="Legale" title="Cookie" updated="5 dicembre 2026">
          <p>
            MerciusSearch non usa cookie di profilazione, pubblicità o
            statistica di terze parti. Non c’è un banner perché non chiediamo
            consenso per tracciarti.
          </p>
          <h2>Memoria locale</h2>
          <p>
            Il browser conserva sul dispositivo due dati del negozio, non
            inviati a un server:
          </p>
          <ul>
            <li>
              <strong>MerciusSearchCart</strong>: capi nel carrello e quantità.
            </li>
            <li>
              <strong>MerciusSearchOrder</strong>: ultimo riepilogo di
              spedizione e numero d’ordine dimostrativo.
            </li>
          </ul>
          <h2>Quanto restano</h2>
          <p>
            Restano finché non li cancelli dai dati del sito nel browser, non
            svuoti la memoria locale o non usi una finestra che non conserva i
            dati. Chiudere la scheda non li elimina da sola.
          </p>
          <h2>Cookie tecnici</h2>
          <p>
            Il sito può usare solo cookie strettamente necessari a caricare le
            pagine. Non servono a riconoscerti tra una visita e l’altra per
            scopi pubblicitari.
          </p>
          <p>
            Il trattamento dei dati di spedizione è descritto nella{" "}
            <Link href="/privacy">privacy policy</Link>.
          </p>
        </LegalDocument>
      </div>
    </main>
  );
}
