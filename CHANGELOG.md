## 1.2.1

- Размер стака перечитывается, пока предмет лежит на земле: если он загрузился позже или вырос, счёт исправляется.
- В журнал `config/events.log` попадают выросшие стаки и предметы, исчезнувшие до чтения.

---

- A pile's size is read again while it lies on the ground: one that arrives late or grows is counted in full.
- `config/events.log` also records grown piles and items gone before they could be read.
