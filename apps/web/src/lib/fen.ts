// The server normalises FENs (move counters and an unusable en-passant square can differ),
// so positions are compared by piece placement, side to move and castling rights only.
export function positionKey(fen: string): string {
  return fen.split(" ").slice(0, 3).join(" ");
}

export function samePosition(a: string, b: string): boolean {
  return positionKey(a) === positionKey(b);
}
