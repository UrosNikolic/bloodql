CREATE TABLE authors (id integer primary key autoincrement, name text not null, born date default (date('now')), "odd ""name" text default 'it''s');
CREATE TABLE sqlite_sequence(name,seq);
CREATE TABLE books (id integer primary key, author_id integer not null references authors (id) on delete cascade, title text not null collate nocase, pages int default 0 check (pages >= 0), price real, unique (author_id, title));
CREATE TABLE shelves (room text, nr integer, primary key (room, nr)) without rowid;
CREATE TABLE places (book_id integer references books, room text, nr integer, foreign key (room, nr) references shelves (room, nr), primary key (book_id));
CREATE INDEX books_title on books (title);
CREATE VIEW long_books as select * from books where pages > 500;
/* long_books(id,author_id,title,pages,price) */
CREATE TRIGGER seen after insert on books begin update authors set name = name where id = new.author_id; end;
