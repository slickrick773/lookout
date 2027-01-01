// Draws and packs away from the page, so that it goes on answering.
import { MapFile, SIDE, ZOOMS } from './map_file.mjs';
import { drawSquares } from './map_draw.mjs';
onmessage = async ({ data: { name, box, date, drawn } }) => {
  try {
    const file = new MapFile({ name, box, date }), canvas = new OffscreenCanvas(SIDE, SIDE);
    let told = 0;
    for (const zoom of ZOOMS) await drawSquares(drawn, box, zoom, async square => {
      await file.add(square);
      if (Date.now() - told > 200) { told = Date.now(); postMessage({ done: file.done, of: file.count }); }
    }, canvas);
    postMessage({ map: file.blob(), squares: file.count, ways: drawn.ways.length, areas: drawn.areas.length });
  } catch (error) { postMessage({ error: String(error?.message ?? error) }); }
};
