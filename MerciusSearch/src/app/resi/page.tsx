import { LegalDocument } from "@/components/LegalDocument";

export const metadata = {
  title: "Politica di reso",
  description:
    "Come rendere un capo MerciusSearch: 14 giorni, condizioni e capi esclusi.",
};

export default function ReturnsPage() {
  return (
    <main className="page">
      <div className="wrap">
        <LegalDocument
          eyebrow="Legale"
          title="Politica di reso"
          updated="5 dicembre 2026"
        >
          <p>
            Puoi recedere dall’acquisto di un capo MerciusSearch entro 14 giorni
            dalla consegna, senza indicare il motivo. Il termine è quello
            previsto per i contratti a distanza.
          </p>
          <h2>Condizioni del capo</h2>
          <ul>
            <li>Il capo non è stato indossato, lavato o alterato.</li>
            <li>Etichette e cartellini sono ancora attaccati.</li>
            <li>La confezione originale, se presente, viene restituita.</li>
            <li>Profumi e capi sigillati per igiene si rendono solo se il sigillo è intatto.</li>
          </ul>
          <h2>Capi esclusi</h2>
          <p>
            Non si accettano resi di capi su misura o personalizzati, né di
            biancheria e costumi da bagno se il sigillo igienico è stato rimosso.
          </p>
          <h2>Come chiedere il reso</h2>
          <p>
            Scrivi all’indirizzo email usato in fase di ordine, con il numero
            d’ordine e i capi da rendere. Ti indichiamo l’indirizzo di
            restituzione. Le spese di spedizione del reso sono a carico di chi
            acquista, salvo capo difettoso o diverso da quello ordinato.
          </p>
          <h2>Rimborso</h2>
          <p>
            Il rimborso avviene con lo stesso mezzo usato per il pagamento,
            entro 14 giorni dal ricevimento del capo o dalla prova della
            spedizione. Il checkout di questo negozio è dimostrativo: non
            addebita pagamenti e non spedisce ordini reali.
          </p>
        </LegalDocument>
      </div>
    </main>
  );
}
