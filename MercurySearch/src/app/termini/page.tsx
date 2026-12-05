import { LegalDocument } from "@/components/LegalDocument";
import Link from "next/link";

export const metadata = {
  title: "Termini e condizioni",
  description:
    "Condizioni di vendita di MercurySearch per capi, profumi e checkout dimostrativo.",
};

export default function TermsPage() {
  return (
    <main className="page">
      <div className="wrap">
        <LegalDocument
          eyebrow="Legale"
          title="Termini e condizioni"
          updated="5 dicembre 2026"
        >
          <p>
            Questi termini regolano l’uso del negozio MercurySearch e l’acquisto
            di abbigliamento, profumi e accessori proposti nel catalogo. I
            prezzi sono in euro e includono l’IVA quando indicati come totali
            di riga.
          </p>
          <h2>Ordine</h2>
          <p>
            Il carrello raccoglie i capi scelti. Il checkout chiede i dati di
            spedizione e mostra un numero d’ordine. In questa versione il
            checkout è dimostrativo: non conclude un contratto di vendita, non
            addebita carte e non affida i capi a un corriere.
          </p>
          <h2>Capi e disponibilità</h2>
          <p>
            Descrizioni, colori e prezzi sono quelli visibili nella scheda al
            momento in cui il capo entra nel carrello. Un capo su misura o con
            misure prese sul corpo segue le esclusioni indicate nella{" "}
            <Link href="/resi">politica di reso</Link>.
          </p>
          <h2>Spedizione e reso</h2>
          <p>
            Quando un ordine è reale, i tempi e i costi di spedizione sono
            comunicati prima del pagamento. Il recesso di 14 giorni e le
            condizioni del capo reso sono descritti nella politica di reso.
          </p>
          <h2>Uso del sito</h2>
          <p>
            Non è consentito usare il sito per inviare dati falsi, interferire
            con il funzionamento delle pagine o copiare il catalogo per
            rivenderlo. I testi e il marchio MercurySearch restano del negozio.
          </p>
          <h2>Legge applicabile</h2>
          <p>
            Si applica la legge italiana. Per chi acquista come consumatore
            restano i diritti che la legge non permette di escludere, compreso
            il foro del proprio luogo di residenza quando previsto.
          </p>
        </LegalDocument>
      </div>
    </main>
  );
}
