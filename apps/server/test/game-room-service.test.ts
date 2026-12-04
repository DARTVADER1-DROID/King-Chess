import test from "node:test";
import assert from "node:assert/strict";
import { EventEmitter, once } from "node:events";
import { GameRoomService } from "../src/application/games/GameRoomService.js";

class FakeSocket extends EventEmitter {
  readonly rooms = new Set<string>();
  connected = true;

  constructor(readonly id: string, private readonly peers: () => FakeSocket[]) { super(); this.rooms.add(id); }

  async join(room: string) { this.rooms.add(room); }
  async leave(room: string) { this.rooms.delete(room); }

  to(room: string) {
    return {
      emit: (event: string, ...args: unknown[]) => {
        for (const peer of this.peers()) {
          if (peer !== this && peer.rooms.has(room)) peer.emit(event, ...args);
        }
      }
    };
  }
}

class FakeIo extends EventEmitter {
  readonly sockets = new Set<FakeSocket>();

  createSocket(id: string) {
    const socket = new FakeSocket(id, () => [...this.sockets]);
    this.sockets.add(socket);
    return socket;
  }

  to(room: string) {
    return {
      emit: (event: string, ...args: unknown[]) => {
        for (const socket of this.sockets) {
          if (socket.rooms.has(room)) socket.emit(event, ...args);
        }
      }
    };
  }
}

test("creates a room, joins a second player and broadcasts server-validated moves", async () => {
  const io = new FakeIo();
  const service = new GameRoomService(io as never);
  const white = io.createSocket("white-socket");
  const black = io.createSocket("black-socket");
  service.attach(white as never);
  service.attach(black as never);

  const createdEvent = once(white, "game:created");
  white.emit("game:create", { username: "Alice" });
  const [created] = await createdEvent;
  assert.equal(created.phase, "waiting");
  assert.equal(created.players.white.username, "Alice");
  assert.equal(created.players.black, null);

  const joinedEvent = once(black, "game:joined");
  const whiteUpdate = once(white, "game:state");
  black.emit("game:join", { gameId: created.gameId, username: "Bob" });
  const [joined] = await joinedEvent;
  await whiteUpdate;
  assert.equal(joined.phase, "active");
  assert.equal(joined.players.black.username, "Bob");

  const whiteMove = once(white, "game:state");
  const blackMove = once(black, "game:state");
  white.emit("game:move", { gameId: created.gameId, from: "e2", to: "e4" });
  const [whiteState] = await whiteMove;
  const [blackState] = await blackMove;
  assert.equal(whiteState.fen, blackState.fen);
  assert.equal(whiteState.turn, "b");
  assert.equal(whiteState.moveHistory.at(-1).san, "e4");

  const rejected = once(white, "game:error");
  white.emit("game:move", { gameId: created.gameId, from: "d2", to: "d4" });
  const [error] = await rejected;
  assert.equal(error.code, "NOT_YOUR_TURN");

  const ended = once(white, "game:ended");
  black.emit("game:leave");
  const [event] = await ended;
  assert.equal(event.gameId, created.gameId);
  assert.equal(event.reason, "player-left");
});


test("supports draw offers, declines, acceptance and resignation", async () => {
  const io = new FakeIo();
  const service = new GameRoomService(io as never);
  const white = io.createSocket("white-draw");
  const black = io.createSocket("black-draw");
  service.attach(white as never);
  service.attach(black as never);

  const createdEvent = once(white, "game:created");
  white.emit("game:create", { username: "Alice" });
  const [created] = await createdEvent;
  const joinedEvent = once(black, "game:joined");
  black.emit("game:join", { gameId: created.gameId, username: "Bob" });
  await joinedEvent;

  const offeredEvent = once(black, "game:state");
  white.emit("game:draw-offer");
  const [offered] = await offeredEvent;
  assert.equal(offered.drawOfferBy, "w");
  const declinedEvent = once(white, "game:state");
  black.emit("game:draw-response", { accept: false });
  const [declined] = await declinedEvent;
  assert.equal(declined.drawOfferBy, null);
  assert.equal(declined.result, null);

  const offeredAgain = once(black, "game:state");
  white.emit("game:draw-offer");
  await offeredAgain;
  const acceptedEvent = once(white, "game:state");
  black.emit("game:draw-response", { accept: true });
  const [accepted] = await acceptedEvent;
  assert.equal(accepted.result, "draw");
  assert.equal(accepted.phase, "finished");

  const anotherIo = new FakeIo();
  const anotherService = new GameRoomService(anotherIo as never);
  const resigning = anotherIo.createSocket("white-resign");
  const opponent = anotherIo.createSocket("black-resign");
  anotherService.attach(resigning as never);
  anotherService.attach(opponent as never);
  const roomCreated = once(resigning, "game:created");
  resigning.emit("game:create", { username: "Carol" });
  const [room] = await roomCreated;
  const roomJoined = once(opponent, "game:joined");
  opponent.emit("game:join", { gameId: room.gameId, username: "Dan" });
  await roomJoined;
  const resignedEvent = once(opponent, "game:state");
  resigning.emit("game:resign");
  const [resigned] = await resignedEvent;
  assert.equal(resigned.result, "white-resigned");
  assert.equal(resigned.phase, "finished");
});


test("rejects resignation before a second player joins and rejects joining finished rooms", async () => {
  const io = new FakeIo();
  const service = new GameRoomService(io as never);
  const white = io.createSocket("white-before-start");
  const black = io.createSocket("black-after-start");
  const observer = io.createSocket("late-joiner");
  service.attach(white as never);
  service.attach(black as never);
  service.attach(observer as never);

  const createdEvent = once(white, "game:created");
  white.emit("game:create", { username: "Alice" });
  const [created] = await createdEvent;

  const resignError = once(white, "game:error");
  white.emit("game:resign");
  const [resignFailure] = await resignError;
  assert.equal(resignFailure.code, "CANNOT_RESIGN");

  const joinedEvent = once(black, "game:joined");
  black.emit("game:join", { gameId: created.gameId, username: "Bob" });
  await joinedEvent;

  const drawOffer = once(black, "game:state");
  white.emit("game:draw-offer");
  await drawOffer;
  const drawAccepted = once(white, "game:state");
  black.emit("game:draw-response", { accept: true });
  const [finished] = await drawAccepted;
  assert.equal(finished.phase, "finished");
  assert.equal(finished.result, "draw");

  const joinError = once(observer, "game:error");
  observer.emit("game:join", { gameId: created.gameId, username: "Charlie" });
  const [joinFailure] = await joinError;
  assert.equal(joinFailure.code, "GAME_ALREADY_FINISHED");
});
