# vimp.app

The website and the public server list run on one Cloudflare Worker.

| File | What it is |
|---|---|
| `index.html` | The page served at `https://vimp.app/`. Edit this one. |
| `worker.js` | The Worker: the page at `/`, plus `POST /heartbeat` and `GET /servers` for the masterlist ([docs/MASTERLIST.md](../docs/MASTERLIST.md)). |
| `build.mjs` | Puts `index.html` inside `worker.js` as one file, `dist/worker.js`, for the dashboard editor. |
| `wrangler.toml.example` | Template for deploying with Wrangler. |

The Worker needs one binding: a KV namespace named `SERVERS`. The repo keeps no account id, namespace id, API token
or other secret; those stay in Cloudflare (or in your own `wrangler.toml`, which git ignores).

## Deploying

From the Cloudflare dashboard:

```
node site/build.mjs
```

then paste `site/dist/worker.js` into the Worker's editor and deploy.

With Wrangler: copy `wrangler.toml.example` to `wrangler.toml`, fill in the KV namespace id, and from `site/`:

```
npx wrangler deploy
```

## Community links

Discord, Fluxer and GitHub appear in the page's nav, hero, Community section and footer. The launcher shows the same
links in its footer (`launcher/app.js`, opened by `cli/src/window.rs`, which only opens the addresses in its own list).
If an invite changes, update both places.
