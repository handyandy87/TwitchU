// Renders the branding SVGs in source/ to PNGs with Playwright's WebKit: transparent
// background, whole mark at one width, plus the same canvas twice, the blue U alone (the
// U_logo path) and the purple mark alone (everything else).
//   NODE_PATH=<dir with playwright> node render_source.mjs
import { createRequire } from "module";
import fs from "fs";
import path from "path";
import { fileURLToPath } from "url";

const require = createRequire(import.meta.url);
const { webkit } = require("playwright");
const here = path.join(path.dirname(fileURLToPath(import.meta.url)), "source");

const JOBS = [
  ["TwitchU_icon_2012.svg", 960, "TwitchU_icon_2012-960"],
  ["TwitchU_logo_wordmark_only.svg", 1920, "TwitchU_logo_wordmark_only-1920"],
];

const browser = await webkit.launch();
for (const [file, width, base] of JOBS) {
  const svg = fs.readFileSync(path.join(here, file), "utf8").replace(/^<\?xml[^>]*\?>/, "");
  const [, , vw, vh] = svg.match(/viewBox="([^"]+)"/)[1].split(/\s+/).map(Number);
  const height = Math.ceil((width * vh) / vw);
  const page = await browser.newPage({ viewport: { width, height }, deviceScaleFactor: 1 });
  await page.setContent(
    `<style>html,body{margin:0;background:transparent}svg{display:block;width:${width}px;height:${height}px}</style>${svg}`);
  const shots = [
    ["", () => {}],
    ["-purple", () => document.getElementById("U_logo").style.display = "none"],
    ["-blue", () => document.querySelectorAll("svg *:not(#U_logo)").forEach(e => e.style.display = "none")],
  ];
  for (const [suffix, hide] of shots) {
    await page.reload();
    await page.setContent(
      `<style>html,body{margin:0;background:transparent}svg{display:block;width:${width}px;height:${height}px}</style>${svg}`);
    await page.evaluate(hide);
    await page.screenshot({ path: path.join(here, base + suffix + ".png"), omitBackground: true });
  }
  await page.close();
}
await browser.close();
