export const TOPICS = [
  { id: "mondo", label: "Mondo", hint: "Notizie e conoscenza di interesse globale" },
  { id: "hacking-etico", label: "Hacking etico", hint: "Sicurezza difensiva, advisory e buone pratiche" },
  { id: "hi-tech", label: "Sviluppo hi-tech", hint: "Standard, ricerca e sviluppo tecnologico" },
  { id: "innovazioni", label: "Innovazioni informatiche", hint: "Informatica, software e nuove architetture" },
] as const;

export type TopicId = (typeof TOPICS)[number]["id"];

export function isTopicId(value: string | null | undefined): value is TopicId {
  return TOPICS.some((topic) => topic.id === value);
}

export function topicLabel(id: string): string {
  return TOPICS.find((topic) => topic.id === id)?.label ?? id;
}
