import Link from "next/link";

export function SiteHeader() {
  return (
    <header className="site-header">
      <Link className="brand" href="/">
        Temario
      </Link>
      <nav aria-label="Principale">
        <Link href="/">Cerca</Link>
        <Link href="/fonti">Fonti</Link>
        <Link href="/regole">Regole</Link>
      </nav>
    </header>
  );
}
