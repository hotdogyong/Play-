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
  constructor(module) {
    this.module = module;
    this.file = null;
    this.done = false;
  }

  read(address, offset, size) {
    this.done = false;
    this.file
      .slice(offset, offset + size)
      .arrayBuffer()
      .then((data) => {
        // The memory might have grown since the last time views on it were created.
        new Uint8Array(this.module.wasmMemory.buffer).set(new Uint8Array(data), address);
        this.done = true;
      })
      .catch((error) => {
        console.error(error);
        showFatalError("讀取遊戲檔失敗，請重新整理網頁，再選一次檔案。");
      });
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

function releaseAllKeys() {
  for (const [code, sources] of heldKeys) {
    for (const source of [...sources]) setKey(code, source, false);
  }
}

function setupInput() {
  for (const button of document.querySelectorAll("[data-key]")) {
    const code = button.dataset.key;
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
  window.addEventListener("blur", releaseAllKeys);

  const setupToggle = (id, setting, defaultValue, apply) => {
    const button = $(id);
    const set = (enabled) => {
      button.setAttribute("aria-pressed", enabled);
      releaseAllKeys();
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
const CARD_RARITIES = { U: "Ultra Rare", G: "金卡", S: "銀卡", B: "銅卡", N: "普卡", P: "贈品" };
const CARD_VERSIONS = {
  ...Object.fromEntries([8, 7, 6, 5, 4, 3, 2, 1].map((n) => [`E${n}`, `Evolution ${n}`])),
  ...Object.fromEntries([6, 5, 4, 3, 2, 1].map((n) => [`V${n}`, `第 ${n} 彈`])),
  P: "贈品卡",
};

const cards = { all: [], rows: [], type: "all", starred: new Set() };

function sendCard(card, row) {
  play.sendBarcode(card.c);
  for (const other of document.querySelectorAll("#cardList .sent")) other.classList.remove("sent");
  row.querySelector(".card").classList.add("sent");
  $("cardStatus").textContent = `已刷卡：${card.e}`;
}

function setStarred(card, star, starred) {
  if (starred) cards.starred.add(card.c);
  else cards.starred.delete(card.c);
  star.setAttribute("aria-pressed", starred);
  star.setAttribute("aria-label", `${starred ? "取消收藏" : "收藏"} ${card.e}`);
  star.textContent = starred ? "★" : "☆";
}

function createCardRow(card) {
  const row = document.createElement("li");
  const button = document.createElement("button");
  button.className = "card";
  const details = document.createElement("small");
  details.textContent = [card.n, CARD_TYPES[card.t], CARD_RARITIES[card.r]].filter(Boolean).join("・");
  button.append(card.e, details);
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
  let count = 0;
  cards.all.forEach((card, index) => {
    const text = `${card.e} ${card.n} ${card.n.replace("-", "")}`.toLowerCase();
    const visible =
      (cards.type === "all" || (cards.type === "starred" ? cards.starred.has(card.c) : card.t === cards.type)) &&
      (version === "" || card.v.includes(version)) &&
      words.every((word) => text.includes(word));
    cards.rows[index].hidden = !visible;
    if (visible) count++;
  });
  $("cardStatus").textContent =
    count !== 0 ? `${count} 張，遊戲要求刷卡時點一下就送出` : cards.type === "starred" ? "還沒有收藏，點卡片右邊的 ☆ 就會加進來" : "找不到符合的卡片";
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
  $("cardVersion").addEventListener("change", filterCards);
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
  cards.rows = cards.all.map(createCardRow);
  $("cardList").append(...cards.rows);
  filterCards();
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
  setInterval(() => saves.store(), 3000);

  let lastTime = performance.now();
  setInterval(() => {
    const now = performance.now();
    const frames = play.getFrames();
    play.clearStats();
    $("fps").textContent = running ? `${Math.round((frames * 1000) / (now - lastTime))} 畫面/秒` : "";
    lastTime = now;
  }, 1000);

  setFileInputEnabled(true);
  setStatus("");
}

main().catch((error) => {
  console.error(error);
  setStatus(`載入失敗：${error.message ?? error}`, true);
});
