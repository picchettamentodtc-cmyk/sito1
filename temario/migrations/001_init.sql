create table if not exists documents (
  id bigserial primary key,
  url text not null unique,
  title text not null,
  snippet text not null,
  source text not null,
  topic text not null,
  published_at timestamptz,
  indexed_at timestamptz not null default now(),
  search_vector tsvector
);

create index if not exists documents_topic_idx on documents (topic);
create index if not exists documents_search_idx on documents using gin (search_vector);

create table if not exists sources (
  id text primary key,
  name text not null,
  homepage text not null,
  last_status text,
  last_error text,
  last_fetched_at timestamptz,
  document_count integer not null default 0
);

create table if not exists acquire_state (
  id integer primary key,
  last_started_at timestamptz,
  last_finished_at timestamptz,
  last_status text,
  documents_indexed integer not null default 0
);

insert into acquire_state (id, last_status, documents_indexed)
values (1, 'mai', 0)
on conflict (id) do nothing;
