const SECTOR_SIZE = 0x840;

const EVOLUTION_FILE = { name: "kp012b_k9k8g08u0b.ic31", bootSector: 24576 };

const GAMES = [
  { id: "akaievo8", name: "Animal Kaiser Evolution 8", file: EVOLUTION_FILE },
  { id: "akaievo7", name: "Animal Kaiser Evolution 7", file: EVOLUTION_FILE },
  { id: "akaievo6", name: "Animal Kaiser Evolution 6", file: EVOLUTION_FILE },
  { id: "akaievo5", name: "Animal Kaiser Evolution 5", file: EVOLUTION_FILE },
  { id: "akaievo4", name: "Animal Kaiser Evolution 4", file: EVOLUTION_FILE },
  { id: "akaievo3", name: "Animal Kaiser Evolution 3", file: EVOLUTION_FILE },
  { id: "akaievo2", name: "Animal Kaiser Evolution 2", file: EVOLUTION_FILE },
  { id: "akaievo", name: "Animal Kaiser Evolution", file: EVOLUTION_FILE },
];

// Physical keys to the key codes known by the emulator.
const KEYBOARD = {
  ArrowLeft: "ArrowLeft",
  ArrowRight: "ArrowRight",
  ArrowUp: "ArrowUp",
  ArrowDown: "ArrowDown",
  Enter: "KeyZ",
  NumpadEnter: "KeyZ",
  KeyZ: "KeyZ",
  KeyT: "Key1",
  Digit1: "Key1",
  KeyA: "Player2Left",
  KeyD: "Player2Right",
};

const $ = (id) => document.getElementById(id);

let play = null;
let running = false;

function setStatus(message, isError = false) {
  $("status").textContent = message;
  $("status").classList.toggle("error", isError);
}

function readSetting(name, defaultValue) {
  try {
    return localStorage.getItem(name) ?? defaultValue;
  } catch {
    return defaultValue;
  }
}

function writeSetting(name, value) {
  try {
    localStorage.setItem(name, value);
  } catch {
    // Not being able to remember a setting isn't a problem.
  }
}

// Isolation
//---------------------------------------------------------------------------

async function ensureIsolated() {
  if (window.crossOriginIsolated) {
    sessionStorage.removeItem("isolationReload");
    return true;
  }
  if (!("serviceWorker" in navigator)) return false;
  await navigator.serviceWorker.register("sw.js");
  await navigator.serviceWorker.ready;
  if (sessionStorage.getItem("isolationReload")) return false;
  sessionStorage.setItem("isolationReload", "1");
  location.reload();
  return new Promise(() => {});
}

// Game file
//---------------------------------------------------------------------------

// Same interface as the disc image device of the regular web version.
class ImageDevice {
  // The game stops while it's waiting for data, so what comes next is read ahead of time.
  static READ_AHEAD_COUNT = 2;
  static MAX_BLOCKS = 8;

  constructor(module) {
    this.module = module;
    this.file = null;
    this.done = false;
    this.blocks = new Map();
  }

  loadBlock(offset, size) {
    const key = `${offset}:${size}`;
    let block = this.blocks.get(key);
    if (!block) {
      block = { data: null };
      block.promise = this.file
        .slice(offset, offset + size)
        .arrayBuffer()
        .then((data) => (block.data = new Uint8Array(data)));
      // Errors are handled when the data is really needed, try again in that case.
      block.promise.catch(() => this.blocks.delete(key));
      this.blocks.set(key, block);
      if (this.blocks.size > ImageDevice.MAX_BLOCKS) this.blocks.delete(this.blocks.keys().next().value);
    }
    return block;
  }

  read(address, offset, size) {
    this.done = false;
    const complete = (data) => {
      // The memory might have grown since the last time views on it were created.
      new Uint8Array(this.module.wasmMemory.buffer).set(data, address);
      this.done = true;
    };
    const block = this.loadBlock(offset, size);
    if (block.data) {
      complete(block.data);
    } else {
      block.promise.then(complete).catch((error) => {
        console.error(error);
        showFatalError("讀取遊戲檔失敗，請重新整理網頁，再選一次檔案。");
      });
    }
    for (let i = 1; i <= ImageDevice.READ_AHEAD_COUNT; i++) {
      const nextOffset = offset + i * size;
      if (nextOffset < this.file.size) this.loadBlock(nextOffset, Math.min(size, this.file.size - nextOffset));
    }
  }

  isDone() {
    return this.done;
  }

  getFileSize() {
    return this.file.size;
  }
}

async function checkGameFile(file, game) {
  const offset = game.file.bootSector * SECTOR_SIZE;
  const signature = await file.slice(offset, offset + 7).text();
  return signature === "S147ROM";
}

// Saves
//---------------------------------------------------------------------------

const saves = {
  database: null,
  path: "",
  contents: new Map(),

  async open() {
    this.path = play.getArcadeSavesPath();
    this.database = await new Promise((resolve, reject) => {
      const request = indexedDB.open("play-arcade", 1);
      request.onupgradeneeded = () => request.result.createObjectStore("saves");
      request.onsuccess = () => resolve(request.result);
      request.onerror = () => reject(request.error);
    });
    const store = this.database.transaction("saves").objectStore("saves");
    const [names, values] = await Promise.all(
      [store.getAllKeys(), store.getAll()].map(
        (request) =>
          new Promise((resolve, reject) => {
            request.onsuccess = () => resolve(request.result);
            request.onerror = () => reject(request.error);
          })
      )
    );
    names.forEach((name, index) => {
      play.FS.writeFile(`${this.path}/${name}`, values[index]);
      this.contents.set(name, values[index]);
    });
  },

  store() {
    if (!this.database) return;
    for (const name of play.FS.readdir(this.path)) {
      if (!name.endsWith(".backupram")) continue;
      const data = new Uint8Array(play.FS.readFile(`${this.path}/${name}`));
      const previous = this.contents.get(name);
      if (previous && previous.length === data.length && previous.every((value, index) => value === data[index])) continue;
      this.database.transaction("saves", "readwrite").objectStore("saves").put(data, name);
      this.contents.set(name, data);
    }
  },
};

// Machine settings
//---------------------------------------------------------------------------

// All Animal Kaiser games keep the settings of their test menu the same way: a block of data, protected
// by a checksum, stored twice.
const MACHINE_SAVE = { size: 0x4eb0, copies: [0, 0x4000], checksum: 0xeac };
const MACHINE_DEFAULTS = [
  [0x00, 0x33373356],
  [0x04, 0x017502bc],
  [0x08, 1],
  [0x0c, 1],
  [0x14, 1],
  [0x18, 2],
  [0x1c, 1],
  [0x24, 1],
  [0x28, 60],
  [0x2c, 5],
  [0x34, 100],
  [0x38, 1],
  [0x40, 1],
  [0x44, 1],
];
const FREE_PLAY = 0x10;
const CARD_DISPENSER = 0x30;

function crc32(data) {
  let crc = ~0;
  for (const value of data) {
    crc ^= value;
    for (let bit = 0; bit < 8; bit++) crc = (crc >>> 1) ^ (crc & 1 ? 0xedb88320 : 0);
  }
  return ~crc >>> 0;
}

function isMachineSaveValid(data) {
  if (data?.length !== MACHINE_SAVE.size) return false;
  const view = new DataView(data.buffer, data.byteOffset);
  return (
    view.getUint32(0, true) === MACHINE_DEFAULTS[0][1] &&
    view.getUint32(MACHINE_SAVE.checksum, true) === crc32(data.subarray(0, MACHINE_SAVE.checksum))
  );
}

const machineSavePath = (game) => `${saves.path}/${game.id}.backupram`;

function readMachineSave(game) {
  const path = machineSavePath(game);
  return play.FS.analyzePath(path).exists ? new Uint8Array(play.FS.readFile(path)) : null;
}

// Makes the game playable without opening the test menu: sets if coins are needed, and cards come out after a game.
// This is only done when what's chosen on the page changes, what's changed from the test menu afterwards is kept.
function prepareMachine(game) {
  const setting = `machinePrepared-${game.id}`;
  const payMode = $("payMode").value;
  const previous = readSetting(setting, "").replace("1", "free");
  let data = readMachineSave(game);
  const isValid = isMachineSaveValid(data);
  if (isValid && previous === payMode) return;
  const block = new Uint8Array(MACHINE_SAVE.checksum + 4);
  const view = new DataView(block.buffer);
  if (isValid) {
    block.set(data.subarray(0, block.length));
  } else {
    data = new Uint8Array(MACHINE_SAVE.size);
    for (const [offset, value] of MACHINE_DEFAULTS) view.setUint32(offset, value, true);
  }
  view.setUint32(FREE_PLAY, payMode === "free" ? 1 : 0, true);
  if (!isValid || previous === "") view.setUint32(CARD_DISPENSER, 1, true);
  view.setUint32(MACHINE_SAVE.checksum, crc32(block.subarray(0, MACHINE_SAVE.checksum)), true);
  for (const offset of MACHINE_SAVE.copies) data.set(block, offset);
  play.FS.writeFile(machineSavePath(game), data);
  writeSetting(setting, payMode);
}

// Coins can also be turned on and off from the test menu.
function updateCoinButton() {
  const data = running ? readMachineSave(selectedGame()) : null;
  $("coinButton").hidden = !isMachineSaveValid(data) || new DataView(data.buffer).getUint32(FREE_PLAY, true) !== 0;
}

// Input
//---------------------------------------------------------------------------

// A key can be held from many sources (fingers, keyboard) at the same time.
const heldKeys = new Map();

function setKey(code, source, pressed) {
  if (!play) return;
  const sources = heldKeys.get(code) ?? new Set();
  const wasPressed = sources.size !== 0;
  if (pressed) sources.add(source);
  else sources.delete(source);
  heldKeys.set(code, sources);
  const isPressed = sources.size !== 0;
  if (wasPressed !== isPressed) {
    play.setKeyState(code, isPressed);
    for (const button of document.querySelectorAll(`[data-key="${code}"]`)) {
      button.classList.toggle("pressed", isPressed);
    }
  }
}

function releaseAllKeys({ latched = false } = {}) {
  for (const [code, sources] of heldKeys) {
    for (const source of [...sources]) {
      if (latched || source !== "latch") setKey(code, source, false);
    }
  }
}

function setupInput() {
  for (const button of document.querySelectorAll("[data-key]")) {
    const code = button.dataset.key;
    if (button.dataset.latch !== undefined) {
      // The test menu only stays open while the switch is on.
      button.addEventListener("click", () => setKey(code, "latch", !heldKeys.get(code)?.has("latch")));
      continue;
    }
    button.addEventListener("pointerdown", (event) => {
      event.preventDefault();
      button.setPointerCapture(event.pointerId);
      setKey(code, event.pointerId, true);
    });
    for (const type of ["pointerup", "pointercancel", "lostpointercapture"]) {
      button.addEventListener(type, (event) => setKey(code, event.pointerId, false));
    }
    button.addEventListener("contextmenu", (event) => event.preventDefault());
  }

  // Capture keys before the emulator's own handler, which uses a different layout.
  const onKey = (event) => {
    if (!running || event.metaKey || event.ctrlKey || event.altKey) return;
    if (event.target.matches?.("input, select")) return;
    const pressed = event.type === "keydown";
    if (event.code === "KeyC") {
      if (pressed && !event.repeat) toggleScanner();
    } else if (event.code === "Digit5" || event.code === "Numpad5") {
      if (pressed && !event.repeat) play.insertCoin();
    } else if (KEYBOARD[event.code]) {
      setKey(KEYBOARD[event.code], event.code, pressed);
    } else {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
  };
  window.addEventListener("keydown", onKey, { capture: true });
  window.addEventListener("keyup", onKey, { capture: true });
  window.addEventListener("blur", () => releaseAllKeys());

  const setupToggle = (id, setting, defaultValue, apply) => {
    const button = $(id);
    const set = (enabled) => {
      button.setAttribute("aria-pressed", enabled);
      releaseAllKeys({ latched: true });
      apply(enabled);
    };
    set(readSetting(setting, defaultValue) === "1");
    button.addEventListener("click", () => {
      const enabled = button.getAttribute("aria-pressed") !== "true";
      writeSetting(setting, enabled ? "1" : "0");
      set(enabled);
      button.blur();
    });
  };
  setupToggle("controlsButton", "showControls", "1", (enabled) => ($("controls").hidden = !enabled));
  setupToggle("playersButton", "twoPlayers", "0", (enabled) => (document.querySelector('[data-player="2"]').hidden = !enabled));
  setupToggle("serviceButton", "showService", "0", (enabled) => ($("service").hidden = !enabled));

  const root = document.documentElement;
  const requestFullscreen = root.requestFullscreen ?? root.webkitRequestFullscreen;
  $("fullscreenButton").hidden = !requestFullscreen || matchMedia("(display-mode: fullscreen), (display-mode: standalone)").matches;
  $("fullscreenButton").addEventListener("click", () => {
    if (document.fullscreenElement ?? document.webkitFullscreenElement) {
      (document.exitFullscreen ?? document.webkitExitFullscreen).call(document);
    } else {
      requestFullscreen.call(root);
    }
    $("fullscreenButton").blur();
  });
}

// Card scanner
//---------------------------------------------------------------------------

const scanner = { stream: null, worker: null, timer: 0, busy: false, lastCode: "", lastTime: 0 };

// Loading the barcode library takes a moment, so, this is also called before the scanner is needed.
function prepareScanner() {
  if (scanner.worker) return;
  scanner.worker = new Worker("scan_worker.js");
  scanner.worker.onmessage = (event) => onScanResult(event.data);
}

function isGameCard(text) {
  return /^[\x20-\x7e]{8}$/.test(text);
}

function onScanResult(texts) {
  scanner.busy = false;
  if (!scanner.stream || texts.length === 0) return;
  const text = texts[0];
  const now = performance.now();
  if (text === scanner.lastCode && now - scanner.lastTime < 1500) {
    scanner.lastTime = now;
    return;
  }
  scanner.lastCode = text;
  scanner.lastTime = now;
  if (isGameCard(text)) {
    play.sendBarcode(text);
    $("scannerStatus").textContent = `已送出卡片：${text}`;
  } else {
    $("scannerStatus").textContent = "這不是遊戲卡片的條碼";
  }
}

function captureFrame() {
  const video = $("scannerVideo");
  if (scanner.busy || !scanner.stream || video.videoWidth === 0) return;
  // Same area as what the preview shows, at a size that keeps the thin bars readable.
  const width = Math.min(video.videoWidth, (video.videoHeight * 16) / 9);
  const height = (width * 9) / 16;
  const scale = Math.min(1, 1280 / width);
  scanner.canvas ??= document.createElement("canvas");
  scanner.canvas.width = Math.round(width * scale);
  scanner.canvas.height = Math.round(height * scale);
  const context = scanner.canvas.getContext("2d", { willReadFrequently: true });
  context.drawImage(
    video,
    (video.videoWidth - width) / 2,
    (video.videoHeight - height) / 2,
    width,
    height,
    0,
    0,
    scanner.canvas.width,
    scanner.canvas.height
  );
  const image = context.getImageData(0, 0, scanner.canvas.width, scanner.canvas.height);
  scanner.busy = true;
  scanner.worker.postMessage(image, [image.data.buffer]);
}

async function openScanner() {
  $("scanner").hidden = false;
  $("scannerStatus").textContent = "開啟鏡頭中…";
  prepareScanner();
  try {
    const stream = await navigator.mediaDevices.getUserMedia({
      audio: false,
      video: { facingMode: { ideal: "environment" }, width: { ideal: 1920 }, height: { ideal: 1080 } },
    });
    if ($("scanner").hidden) {
      stream.getTracks().forEach((track) => track.stop());
      return;
    }
    scanner.stream = stream;
    $("scannerVideo").srcObject = stream;
    await $("scannerVideo").play();
    $("scannerStatus").textContent = "遊戲要求刷卡時，把條碼對準畫面";
    scanner.timer = setInterval(captureFrame, 150);
  } catch (error) {
    console.error(error);
    $("scannerStatus").textContent =
      error.name === "NotAllowedError" ? "沒有鏡頭權限，請在瀏覽器設定裡允許這個網頁使用相機" : "無法開啟鏡頭";
  }
}

function closeScanner() {
  clearInterval(scanner.timer);
  scanner.stream?.getTracks().forEach((track) => track.stop());
  scanner.stream = null;
  scanner.busy = false;
  scanner.lastCode = "";
  $("scannerVideo").srcObject = null;
  $("scanner").hidden = true;
}

function toggleScanner() {
  if ($("scanner").hidden) openScanner();
  else closeScanner();
}

// Card list
//---------------------------------------------------------------------------

const CARD_TYPES = { A: "動物", S: "強化", M: "奇蹟" };
const CARD_RARITIES = { U: "究極卡", K: "帝王卡", G: "金卡", S: "銀卡", B: "銅卡", N: "普卡", P: "贈品卡" };
const CARD_VERSIONS = {
  ...Object.fromEntries([8, 7, 6, 5, 4, 3, 2, 1].map((n) => [`E${n}`, `Evolution ${n}`])),
  ...Object.fromEntries([6, 5, 4, 3, 2, 1].map((n) => [`V${n}`, `第 ${n} 彈`])),
  P: "贈品卡",
};
// The list itself goes from the rarest to the most common cards, and from the strongest to the weakest animals.
const CARD_ORDERS = {
  rarity: ["稀有度高到低", () => 0],
  attack: ["攻擊力高到低", (a, b) => (b.a ?? 0) - (a.a ?? 0) || (b.h ?? 0) - (a.h ?? 0)],
  health: ["體力高到低", (a, b) => (b.h ?? 0) - (a.h ?? 0) || (b.a ?? 0) - (a.a ?? 0)],
  number: ["照卡號", (a, b) => "ASM".indexOf(a.t) - "ASM".indexOf(b.t) || (a.n === "") - (b.n === "") || a.n.localeCompare(b.n)],
};

const cards = { all: [], rows: new Map(), type: "all", starred: new Set() };

function sendCard(card, row) {
  play.sendBarcode(card.c);
  for (const other of document.querySelectorAll("#cardList .sent")) other.classList.remove("sent");
  row.querySelector(".card").classList.add("sent");
  $("cardStatus").textContent = `已刷卡：${card.z}`;
}

function setStarred(card, star, starred) {
  if (starred) cards.starred.add(card.c);
  else cards.starred.delete(card.c);
  star.setAttribute("aria-pressed", starred);
  star.setAttribute("aria-label", `${starred ? "取消收藏" : "收藏"} ${card.z}`);
  star.textContent = starred ? "★" : "☆";
}

function createCardRow(card) {
  const row = document.createElement("li");
  const button = document.createElement("button");
  button.className = "card";
  const rarity = document.createElement("span");
  rarity.className = `rarity rarity-${card.r}`;
  rarity.textContent = CARD_RARITIES[card.r];
  const details = document.createElement("small");
  details.textContent = [card.a && `攻擊 ${card.a}・體力 ${card.h}`, card.n, card.e].filter(Boolean).join("・");
  button.append(card.z, rarity, details);
  button.addEventListener("click", () => {
    sendCard(card, row);
    button.blur();
  });
  const star = document.createElement("button");
  star.className = "star";
  setStarred(card, star, cards.starred.has(card.c));
  star.addEventListener("click", () => {
    setStarred(card, star, !cards.starred.has(card.c));
    writeSetting("starredCards", JSON.stringify([...cards.starred]));
    star.blur();
  });
  row.append(button, star);
  return row;
}

function filterCards() {
  const words = $("cardSearch").value.trim().toLowerCase().split(/\s+/).filter(Boolean);
  const version = $("cardVersion").value;
  const rarity = $("cardRarity").value;
  const visible = cards.all.filter((card) => {
    const text = `${card.z} ${card.e} ${card.n} ${card.n.replace("-", "")}`.toLowerCase();
    return (
      (cards.type === "all" || (cards.type === "starred" ? cards.starred.has(card.c) : card.t === cards.type)) &&
      (version === "" || card.v.includes(version)) &&
      (rarity === "" || card.r === rarity) &&
      words.every((word) => text.includes(word))
    );
  });
  visible.sort(CARD_ORDERS[$("cardOrder").value][1]);
  $("cardList").replaceChildren(...visible.map((card) => cards.rows.get(card)));
  $("cardStatus").textContent =
    visible.length !== 0
      ? `${visible.length} 張，遊戲要求刷卡時點一下就送出`
      : cards.type === "starred"
        ? "還沒有收藏，點卡片右邊的 ☆ 就會加進來"
        : "找不到符合的卡片";
  $("cardList").scrollTop = 0;
}

async function setupCards() {
  const button = $("cardsButton");
  button.addEventListener("click", () => {
    const visible = $("cards").hidden;
    $("cards").hidden = !visible;
    button.setAttribute("aria-pressed", visible);
    button.blur();
  });

  $("cardVersion").add(new Option("全部版本", ""));
  for (const [id, name] of Object.entries(CARD_VERSIONS)) $("cardVersion").add(new Option(name, id));
  $("cardRarity").add(new Option("全部稀有度", ""));
  for (const [id, name] of Object.entries(CARD_RARITIES)) $("cardRarity").add(new Option(name, id));
  for (const [id, [name]] of Object.entries(CARD_ORDERS)) $("cardOrder").add(new Option(name, id));
  $("cardOrder").value = readSetting("cardOrder", "rarity");
  if ($("cardOrder").selectedIndex === -1) $("cardOrder").selectedIndex = 0;
  $("cardOrder").addEventListener("change", () => writeSetting("cardOrder", $("cardOrder").value));
  for (const id of ["cardVersion", "cardRarity", "cardOrder"]) $(id).addEventListener("change", filterCards);
  $("cardSearch").addEventListener("input", filterCards);

  try {
    cards.starred = new Set(JSON.parse(readSetting("starredCards", "[]")));
  } catch {
    // Start with no starred cards if they can't be read.
  }
  cards.type = cards.starred.size !== 0 ? "starred" : "all";
  for (const [type, name] of Object.entries({ starred: "收藏", all: "全部", ...CARD_TYPES })) {
    const typeButton = document.createElement("button");
    typeButton.textContent = name;
    typeButton.setAttribute("aria-pressed", type === cards.type);
    typeButton.addEventListener("click", () => {
      cards.type = type;
      for (const other of $("cardTypes").children) other.setAttribute("aria-pressed", other === typeButton);
      filterCards();
      typeButton.blur();
    });
    $("cardTypes").append(typeButton);
  }

  cards.all = await (await fetch("cards.json")).json();
  for (const card of cards.all) cards.rows.set(card, createCardRow(card));
  filterCards();
}

// Performance
//---------------------------------------------------------------------------

const FRAMES_PER_SECOND = 60;
const PERF_HISTORY_LENGTH = 180;
const PERF_SLOWEST_COUNT = 5;

const PERF_COLUMNS = [
  ["時間", (sample) => sample.time.toLocaleTimeString("zh-TW", { hour12: false })],
  ["速度", (sample) => `${Math.round(sample.speed * 100)}%`],
  ["畫面", (sample) => Math.round(sample.fps)],
  ["最久一格", (sample) => `${sample.counters.emulation.maxTime.toFixed(0)} ms`],
  ["模擬", (sample) => formatFrameTime(sample, sample.counters.emulation.time - sample.counters.gsWait.time)],
  ["等繪圖", (sample) => formatFrameTime(sample, sample.counters.gsWait.time)],
  ["繪圖", (sample) => formatFrameTime(sample, sample.counters.gs.time)],
  ["繪圖次數", (sample) => Math.round(sample.drawCalls / Math.max(sample.counters.emulation.count, 1))],
  ["貼圖", (sample) => formatEvents(sample.counters.textureUpload)],
  ["新程式", (sample) => formatEvents(sample.counters.blockCompile)],
  ["新效果", (sample) => `${sample.counters.pipeline.count}・${formatEvents(sample.counters.shaderCompile)}`],
  ["讀檔", (sample) => formatEvents(sample.counters.discRead)],
  ["略過", (sample) => sample.counters.droppedPresent.count],
];

// What the emulator can be busy with, along with what's shown for it.
const PERF_ACTIVITIES = {
  ee: "主程式",
  eeOs: "系統",
  vu0: "向量0",
  vu1: "向量1",
  vu1Packet: "送繪圖",
  dma: "傳輸",
  iop: "周邊",
  spu: "音效",
  blockCreate: "換程式",
  gsWait: "等繪圖",
  other: "其他",
};
const PERF_HOTSPOT_COUNT = 10;

const perf = { history: [], lastTime: 0, pipelines: "" };

function formatFrameTime(sample, time) {
  return (Math.max(time, 0) / Math.max(sample.counters.emulation.count, 1)).toFixed(1);
}

function formatEvents(counter) {
  return counter.count === 0 ? "0" : `${counter.count}／${Math.round(counter.time)} ms`;
}

// How much time was lost, in milliseconds.
function perfSeverity(sample) {
  return Math.max((1 - sample.speed) * 1000, sample.counters.emulation.maxTime - 1000 / FRAMES_PER_SECOND);
}

// Combines the seconds during which the game was too slow, since that's what needs to be improved.
function perfDetails() {
  const slow = perf.history.filter((sample) => sample.speed < 0.9);
  const samples = slow.length !== 0 ? slow : perf.history;
  const frames = Math.max(samples.reduce((sum, sample) => sum + sample.counters.emulation.count, 0), 1);
  const emulationTime = samples.reduce((sum, sample) => sum + sample.counters.emulation.time, 0);
  const activities = {};
  const counters = {};
  const hotspots = {};
  for (const { emulation } of samples) {
    for (const [name, count] of Object.entries(emulation.activities)) activities[name] = (activities[name] ?? 0) + count;
    for (const [name, count] of Object.entries(emulation.counters)) counters[name] = (counters[name] ?? 0) + count;
    for (const { activity, address, count } of emulation.hotspots) {
      const name = `${PERF_ACTIVITIES[activity]} ${address.toString(16)}`;
      hotspots[name] = (hotspots[name] ?? 0) + count;
    }
  }
  delete activities.wait;
  const total = Math.max(Object.values(activities).reduce((sum, count) => sum + count, 0), 1);
  const toPercent = (count) => `${((count * 100) / total).toFixed(1)}%`;
  const sortByCount = (values) => Object.entries(values).filter(([, count]) => count !== 0).sort((a, b) => b[1] - a[1]);
  const perFrame = (name) => Math.round((counters[name] ?? 0) / frames).toLocaleString("zh-TW");

  return {
    [slow.length !== 0 ? `變慢的 ${slow.length} 秒花在哪` : "時間花在哪"]: sortByCount(activities)
      .map(([name, count]) => `${PERF_ACTIVITIES[name]} ${((count / total) * (emulationTime / frames)).toFixed(1)} ms`)
      .join("、"),
    最常執行的位置: sortByCount(hotspots)
      .slice(0, PERF_HOTSPOT_COUNT)
      .map(([name, count]) => `${name}（${toPercent(count)}）`)
      .join("、"),
    每格工作量: [
      `主程式閒置 ${Math.round(((counters.eeIdleTicks ?? 0) * 100) / Math.max(counters.eeTicks ?? 0, 1))}%`,
      `主程式 ${perFrame("eeBlocks")} 段`,
      `周邊 ${perFrame("iopBlocks")} 段`,
      `向量 ${perFrame("vuBlocks")} 段`,
      `向量程式 ${perFrame("vu1Programs")} 次`,
    ].join("、"),
  };
}

function showPerf() {
  const slowest = [...perf.history].sort((a, b) => perfSeverity(b) - perfSeverity(a)).slice(0, PERF_SLOWEST_COUNT);
  const createRow = (sample) => {
    const row = document.createElement("tr");
    for (const [, format] of PERF_COLUMNS) row.insertCell().textContent = format(sample);
    return row;
  };
  $("perfNow").replaceChildren(...perf.history.slice(-1).map(createRow));
  $("perfSlowest").replaceChildren(...slowest.map(createRow));
  $("perfDetails").replaceChildren(
    ...Object.entries(perfDetails()).flatMap(([name, value]) => {
      const term = document.createElement("dt");
      const description = document.createElement("dd");
      term.textContent = name;
      description.textContent = value;
      return [term, description];
    })
  );
}

function updatePerf() {
  const now = performance.now();
  const elapsed = (now - perf.lastTime) / 1000;
  perf.lastTime = now;
  const frames = play.getFrames();
  const drawCalls = play.getDrawCalls();
  const counters = play.fetchPerfCounters();
  const emulation = play.fetchEmulationStats();
  play.clearStats();
  $("fps").hidden = !running;
  if (!running || document.hidden) return;

  const fps = frames / elapsed;
  $("fps").textContent = `${Math.round(fps)} 畫面/秒`;
  perf.history.push({ time: new Date(), fps, speed: counters.emulation.count / elapsed / FRAMES_PER_SECOND, drawCalls, counters, emulation });
  if (perf.history.length > PERF_HISTORY_LENGTH) perf.history.shift();
  if (!$("perf").hidden) showPerf();
}

// Browsers need some time to get ready to draw something the first time, which makes the game stutter.
// Remember what has been needed so far to get it done before the game starts the next time.
function storePipelines() {
  const pipelines = play.getPipelines();
  if (pipelines === "" || pipelines === perf.pipelines) return;
  perf.pipelines = pipelines;
  writeSetting("pipelines1", pipelines);
}

function setupPerf() {
  $("perfColumns").append(
    ...PERF_COLUMNS.map(([name]) => {
      const cell = document.createElement("th");
      cell.scope = "col";
      cell.textContent = name;
      return cell;
    })
  );
  $("perfSlowestTitle").colSpan = PERF_COLUMNS.length;
  $("fps").addEventListener("click", () => {
    const visible = $("perf").hidden;
    $("perf").hidden = !visible;
    $("fps").setAttribute("aria-pressed", visible);
    if (visible) showPerf();
    $("fps").blur();
  });

  play.preparePipelines(readSetting("pipelines1", ""));
  perf.lastTime = performance.now();
  setInterval(updatePerf, 1000);
  setInterval(storePipelines, 3000);
}

// Startup
//---------------------------------------------------------------------------

function showFatalError(message) {
  running = false;
  $("start").hidden = false;
  setStatus(message, true);
}

function setFileInputEnabled(enabled) {
  $("fileLabel").classList.toggle("disabled", !enabled);
  $("fileInput").disabled = !enabled;
}

function selectedGame() {
  return GAMES.find((game) => game.id === $("gameSelect").value);
}

async function startGame(file) {
  const game = selectedGame();
  setStatus("檢查遊戲檔…");
  if (!(await checkGameFile(file, game))) {
    setStatus(`這個檔案不是 ${game.name} 的遊戲檔，請選 ${game.file.name}（不能是 zip）。`, true);
    return;
  }
  writeSetting("game", game.id);
  setFileInputEnabled(false);
  setStatus("啟動中…");
  prepareMachine(game);
  play.discImageDevice.file = file;
  play.onArcadeBoot = (errorMessage) => {
    if (errorMessage) {
      showFatalError(`啟動失敗：${errorMessage}`);
      setFileInputEnabled(true);
      return;
    }
    running = true;
    $("start").hidden = true;
    $("scanButton").hidden = false;
    $("cardsButton").hidden = false;
    updateCoinButton();
    prepareScanner();
    navigator.wakeLock?.request("screen").catch(() => {});
  };
  play.bootArcade(`${game.id}.arcadedef`);
}

function pickFile(file) {
  if (file) startGame(file).catch((error) => setStatus(`無法讀取檔案：${error.message}`, true));
}

function setupPage() {
  for (const game of GAMES) $("gameSelect").add(new Option(game.name, game.id));
  $("gameSelect").value = readSetting("game", GAMES[0].id);
  if ($("gameSelect").selectedIndex === -1) $("gameSelect").selectedIndex = 0;
  const updateHint = () => ($("fileHint").textContent = `需要 ${selectedGame().file.name}，檔案只在這台裝置上讀取，不會上傳。`);
  $("gameSelect").addEventListener("change", updateHint);
  $("payMode").value = readSetting("payMode", "coin");
  $("payMode").addEventListener("change", () => writeSetting("payMode", $("payMode").value));
  updateHint();

  $("fileInput").addEventListener("change", (event) => {
    pickFile(event.target.files[0]);
    event.target.value = "";
  });

  // Dropping the file on the page also works, from the Files app on an iPad for example.
  window.addEventListener("dragover", (event) => event.preventDefault());
  window.addEventListener("drop", (event) => {
    event.preventDefault();
    if (!$("fileInput").disabled) pickFile(event.dataTransfer.files[0]);
  });

  $("coinButton").addEventListener("click", () => {
    play.insertCoin();
    $("coinButton").blur();
  });
  $("scanButton").addEventListener("click", () => {
    toggleScanner();
    $("scanButton").blur();
  });
  $("scannerClose").addEventListener("click", closeScanner);
  document.addEventListener("visibilitychange", () => {
    if (document.hidden) {
      releaseAllKeys();
      closeScanner();
      if (play) saves.store();
    } else if (running) {
      navigator.wakeLock?.request("screen").catch(() => {});
    }
  });
  setupInput();
  setupCards().catch((error) => {
    console.error(error);
    $("cardStatus").textContent = "卡片清單載入失敗，請重新整理網頁";
  });
}

async function main() {
  setupPage();
  if (!(await ensureIsolated())) {
    setStatus("這個瀏覽器不支援執行模擬器，請更新到最新版的 Safari 或 Chrome。", true);
    return;
  }

  const baseUrl = new URL(".", location.href).href;
  const { default: createPlay } = await import("./Play.js");
  play = await createPlay({
    locateFile: (path) => baseUrl + path,
    mainScriptUrlOrBlob: baseUrl + "Play.js",
  });
  play.discImageDevice = new ImageDevice(play);
  play.ccall("initVm", "", [], []);
  await saves.open().catch((error) => console.warn("Saves won't be kept.", error));
  setInterval(() => {
    saves.store();
    updateCoinButton();
  }, 3000);

  setupPerf();
  setFileInputEnabled(true);
  setStatus("");
}

main().catch((error) => {
  console.error(error);
  setStatus(`載入失敗：${error.message ?? error}`, true);
});
