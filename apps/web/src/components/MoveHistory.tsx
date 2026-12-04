interface MoveHistoryProps {
  moves: string[];
}

/** Read-only move history; the canonical game position remains owned by App/session. */
export default function MoveHistory({ moves }: MoveHistoryProps) {
  const fullMoveCount = Math.ceil(moves.length / 2);
  return (
    <section className="side-card moves-card history-card" aria-labelledby="move-history-title">
      <div className="card-title-row">
        <div><p className="eyebrow">MOVE TRACKER</p><h2 id="move-history-title">Move history</h2></div>
        <span className="count-tag" aria-label={`${moves.length} half moves`}>{moves.length}</span>
      </div>
      <div className="move-list" role="list" aria-label="Played moves">
        {moves.length === 0 ? <p className="empty-state">Your moves will appear here.</p> :
          Array.from({ length: fullMoveCount }, (_, index) => (
            <div className="move-row" role="listitem" key={index}>
              <span className="move-number">{index + 1}.</span>
              <span>{moves[index * 2] ?? "—"}</span>
              <span>{moves[index * 2 + 1] ?? "…"}</span>
            </div>
          ))}
      </div>
    </section>
  );
}
