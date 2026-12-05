import type { ReactNode } from "react";
import styles from "./LegalDocument.module.css";

export function LegalDocument({
  eyebrow,
  title,
  updated,
  children,
}: {
  eyebrow: string;
  title: string;
  updated: string;
  children: ReactNode;
}) {
  return (
    <article className={styles.document} lang="it">
      <header className={styles.intro}>
        <p className="eyebrow">{eyebrow}</p>
        <h1>{title}</h1>
        <p className={styles.updated}>Ultimo aggiornamento: {updated}</p>
      </header>
      <div className={styles.body}>{children}</div>
    </article>
  );
}
