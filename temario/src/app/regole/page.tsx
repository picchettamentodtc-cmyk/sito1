export default function RulesPage() {
  return (
    <div className="page rules">
      <h1>Regole</h1>
      <p className="lede">
        Temario è un motore di ricerca tematico pubblico. Indicizza solo informazioni lecite, da fonti
        pubbliche in elenco chiuso.
      </p>
      <h2>Temi ammessi</h2>
      <ul>
        <li>Mondo: conoscenza e tecnologia di interesse globale.</li>
        <li>Hacking etico: sicurezza difensiva, advisory, patch, hardening e divulgazione responsabile.</li>
        <li>Sviluppo hi-tech: standard, ricerca e sviluppo tecnologico.</li>
        <li>Innovazioni informatiche: software, algoritmi e nuove architetture.</li>
      </ul>
      <h2>Cosa resta fuori</h2>
      <ul>
        <li>Contenuti illegali o dannosi.</li>
        <li>Exploit, malware, furto di credenziali, istruzioni di attacco e dump di dati.</li>
        <li>Pagine fuori dall’elenco delle fonti.</li>
      </ul>
      <p>I risultati mostrano titolo ed estratto breve, poi aprono la fonte originale.</p>
    </div>
  );
}
