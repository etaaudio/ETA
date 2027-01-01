export const title = "Mac Player Receiver Stream Lifecycle";

export const state = (v) => {
  const held = v.openPending || v.rxHold ? " (OPEN outstanding)" : "";
  const send = v.live ? "stream live" : "stream idle";
  return [v.st + held, send];
};

export const group = (v) => {
  if (!v.paired) return "Unpaired";
  if (v.st === "STREAMING") return "Streaming";
  if (v.st === "OPENING") return "Opening";
  return "Idle";
};

export const colors = {
  Unpaired: "tan",
  Idle: "blue",
  Opening: "orange",
  Streaming: "teal",
};

export const step = (action, from, to) => {
  switch (action) {
    case "MacPair": return "Mac pairs on first CAPS";
    case "MacOpen": return "etad sends OPEN";
    case "RxHoldOpen": return "receiver holds OPEN until settled";
    case "RxSettleHold": return "receiver settled: held OPEN replayed";
    case "MacOpenOk": return "OPEN_OK: stream goes live";
    case "MacOpenFail": return "no OPEN_OK: FAULT";
    case "MacClose": return "stop_stream / CLOSE";
    case "MacCloseDone": return "CLOSE finished: READY";
    case "MacFormatChange": return "format change stops the stream";
    case "MacUnpair": return "unpair stops stream and clears hold";
    case "MacFaultRecover": return "FAULT recovers to READY";
    default: return action;
  }
};
