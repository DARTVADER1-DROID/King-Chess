export default function MoveList({ moves }: { moves: readonly string[] }) {
  return (
    <section className="side-card moves-card history-card">
      <div className="card-title-row"><div><p className="eyebrow">MOVE TRACKER</p><h2>Move history</h2></div><span className="count-tag">{moves.length}</span></div>
      <div className="move-list">
        {moves.length === 0 ? <p className="empty-state">Your moves will appear here.</p> :
          Array.from({ length: Math.ceil(moves.length / 2) }, (_, index) => (
            <div className="move-row" key={index}>
              <span className="move-number">{index + 1}.</span>
              <span>{moves[index * 2] ?? "—"}</span>
              <span>{moves[index * 2 + 1] ?? "…"}</span>
            </div>
          ))}
      </div>
    </section>
  );
}
