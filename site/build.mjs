// Writes site/dist/worker.js: worker.js with index.html inside it, one file to paste in the Cloudflare
// dashboard's editor. `wrangler deploy` does not need this: it bundles index.html by itself.
//   node site/build.mjs
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const IMPORT = 'import HTML from "./index.html";';
const html = readFileSync(join(here, "index.html"), "utf8").replace(/\r\n/g, "\n").trimEnd();
const worker = readFileSync(join(here, "worker.js"), "utf8").replace(/\r\n/g, "\n");
if (!worker.includes(IMPORT)) throw new Error(`worker.js no longer has: ${IMPORT}`);
mkdirSync(join(here, "dist"), { recursive: true });
const out = join(here, "dist", "worker.js");
writeFileSync(out, worker.replace(IMPORT, `const HTML = ${JSON.stringify(html)};`));
console.log(`${out} (${html.length} bytes of page)`);
