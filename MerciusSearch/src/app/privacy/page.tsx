import { LegalDocument } from "@/components/LegalDocument";
import Link from "next/link";

export const metadata = {
  title: "Privacy",
  description:
    "Come MerciusSearch tratta i dati di spedizione e il carrello nel browser.",
};

export default function PrivacyPage() {
  return (
    <main className="page">
      <div className="wrap">
        <LegalDocument eyebrow="Legale" title="Privacy" updated="5 dicembre 2026">
          <p>
            Titolare del trattamento è MerciusSearch. Questa informativa
            descrive i dati usati dal negozio di abbigliamento per carrello,
            checkout dimostrativo e pagine del sito.
          </p>
          <h2>Dati trattati</h2>
          <ul>
            <li>Nome, email, indirizzo, città, CAP e Paese inseriti al checkout.</li>
            <li>Capi nel carrello, quantità e numero d’ordine dimostrativo.</li>
            <li>Dati tecnici minimi di navigazione necessari a mostrare le pagine.</li>
          </ul>
          <h2>Dove restano</h2>
          <p>
            Carrello e riepilogo dell’ordine sono salvati nel browser, con la
            memoria locale del sito. Il checkout non invia l’ordine a un server
            e non addebita un pagamento. Non vendiamo i dati e non li cediamo
            per pubblicità.
          </p>
          <h2>Perché li usiamo</h2>
          <p>
            I dati servono a mostrare il carrello, il riepilogo di spedizione e
            il numero d’ordine dimostrativo. La base è l’esecuzione della
            richiesta di acquisto e, per i dati tecnici, il funzionamento del
            sito.
          </p>
          <h2>Conservazione e diritti</h2>
          <p>
            I dati nel browser restano finché non svuoti il carrello, cancelli i
            dati del sito o li rimuove il browser. Puoi chiedere accesso,
            rettifica o cancellazione scrivendo dall’email indicata nell’ordine,
            con oggetto «Privacy». Puoi anche proporre reclamo al Garante per
            la protezione dei dati personali.
          </p>
          <p>
            I dettagli su carrello e memoria locale sono nella{" "}
            <Link href="/cookie">cookie policy</Link>.
          </p>
        </LegalDocument>
      </div>
    </main>
  );
}
