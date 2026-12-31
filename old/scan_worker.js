importScripts("zxing/zxing_reader.js");

ZXingWASM.prepareZXingModule({
  overrides: { locateFile: (path) => new URL("zxing/" + path, self.location.href).href },
  fireImmediately: true,
});

self.onmessage = async (event) => {
  let texts = [];
  try {
    const results = await ZXingWASM.readBarcodes(event.data, {
      formats: ["Code128"],
      tryHarder: true,
      tryRotate: true,
      maxNumberOfSymbols: 1,
    });
    texts = results.filter((result) => result.isValid).map((result) => result.text);
  } catch (error) {
    console.error(error);
  }
  self.postMessage(texts);
};
