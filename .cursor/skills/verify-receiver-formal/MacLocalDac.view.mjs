export const title = "Mac Player Local DAC Lifecycle";

export const state = (v) => {
  const io = v.ioRunning ? "IO running" : "IO stopped";
  const hog = v.hog ? "hogged" : "released";
  return [hog, io];
};

export const group = (v) => {
  if (v.ioRunning) return "Playing";
  if (v.hog) return "Taken";
  return "Free";
};

export const colors = {
  Free: "tan",
  Taken: "blue",
  Playing: "teal",
};

export const step = (action) => {
  switch (action) {
    case "TakeDevice": return "take_device: hog the output";
    case "SetFormat": return "set_format for the song";
    case "StartIo": return "AudioDeviceStart";
    case "CallbackWrite": return "callback writes frames";
    case "CallbackDone": return "callback returns";
    case "StopAndGiveBack": return "stop IO and give_back";
    default: return action;
  }
};
