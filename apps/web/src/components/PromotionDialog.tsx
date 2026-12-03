import { useEffect } from "react";

type PromotionPiece = "q" | "r" | "b" | "n";

interface PromotionDialogProps {
  color: "w" | "b";
  onSelect: (piece: PromotionPiece) => void;
  onCancel: () => void;
}

const OPTIONS: { piece: PromotionPiece; label: string; white: string; black: string }[] = [
  { piece: "q", label: "Queen", white: "♕", black: "♛" },
  { piece: "r", label: "Rook", white: "♖", black: "♜" },
  { piece: "b", label: "Bishop", white: "♗", black: "♝" },
  { piece: "n", label: "Knight", white: "♘", black: "♞" }
];

export default function PromotionDialog({ color, onSelect, onCancel }: PromotionDialogProps) {
  useEffect(() => {
    const handleKeyDown = (event: KeyboardEvent) => {
      if (event.key === "Escape") onCancel();
    };
    window.addEventListener("keydown", handleKeyDown);
    return () => window.removeEventListener("keydown", handleKeyDown);
  }, [onCancel]);

  return (
    <div className="promotion-backdrop" onMouseDown={event => {
      if (event.target === event.currentTarget) onCancel();
    }}>
      <section className="promotion-dialog" role="dialog" aria-modal="true" aria-labelledby="promotion-title">
        <h2 id="promotion-title">Promote pawn</h2>
        <p>Choose the piece for your {color === "w" ? "white" : "black"} pawn.</p>
        <div className="promotion-choices">
          {OPTIONS.map(option => (
            <button
              key={option.piece}
              type="button"
              className="promotion-choice"
              aria-label={`Promote to ${option.label}`}
              onClick={() => onSelect(option.piece)}
            >
              <span className="promotion-piece" aria-hidden="true">
                {color === "w" ? option.white : option.black}
              </span>
              <span>{option.label}</span>
            </button>
          ))}
        </div>
        <button type="button" className="promotion-cancel" onClick={onCancel}>Cancel move</button>
      </section>
    </div>
  );
}
