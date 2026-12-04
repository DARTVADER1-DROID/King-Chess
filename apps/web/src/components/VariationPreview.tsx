interface VariationPreviewProps {
  lineNumber: number;
  moves: string[];
  ply: number;
  onStepBack: () => void;
  onStepForward: () => void;
  onReturn: () => void;
}

/** Controls only the displayed analysis line; it never commits a game move. */
export default function VariationPreview({ lineNumber, moves, ply, onStepBack, onStepForward, onReturn }: VariationPreviewProps) {
  return (
    <section className="variation-preview" aria-label={`Variation preview, line ${lineNumber}`}>
      <div><strong>Previewing line {lineNumber}</strong><small>{moves.join("  ")}</small></div>
      <div className="variation-controls">
        <button className="quiet-button" type="button" onClick={onStepBack} disabled={ply === 0} aria-label="Previous variation move">←</button>
        <span aria-live="polite">{ply}/{moves.length}</span>
        <button className="quiet-button" type="button" onClick={onStepForward} disabled={ply >= moves.length} aria-label="Next variation move">→</button>
        <button className="quiet-button" type="button" onClick={onReturn}>Return to game</button>
      </div>
    </section>
  );
}
