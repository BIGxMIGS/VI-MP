// Node 22+. Run behind HTTPS on the game host. No guild or bot permissions needed.
import { randomBytes } from 'node:crypto';
import { createServer } from 'node:http';
import { readdir, stat, unlink, writeFile } from 'node:fs/promises';
import { isAbsolute, join } from 'node:path';
import { pathToFileURL } from 'node:url';

const lifetime = 300;
const snowflake = value => typeof value === 'string' && /^[1-9]\d{16,19}$/.test(value) && BigInt(value) <= 0xffffffffffffffffn;

async function identify(code, config, request) {
    const body = new URLSearchParams({
        client_id: config.app, client_secret: config.secret, redirect_uri: config.redirect,
        grant_type: 'authorization_code', code,
    });
    const options = { redirect: 'error', signal: AbortSignal.timeout(10000) };
    const token = await request('https://discord.com/api/oauth2/token', { ...options, method: 'POST', body });
    if (!token.ok) return;
    const { access_token, scope } = await token.json();
    if (!access_token || scope !== 'identify') return;
    const user = await request('https://discord.com/api/v10/users/@me', {
        ...options, headers: { Authorization: 'Bearer ' + access_token },
    });
    if (user.ok) return (await user.json()).id;
}

// State belongs to the launcher. It accepts only its own nonce on its ephemeral
// loopback port. The callback cannot select any other host or create a login session.
export function callback(config, request = fetch) {
    const redirect = new URL(config.redirect);
    if (redirect.protocol !== 'https:' || !snowflake(config.app) || !config.secret || !isAbsolute(config.dir)) {
        throw new Error('Check Discord application, HTTPS redirect and absolute private ticket directory');
    }
    return async (req, res) => {
        res.setHeader('Cache-Control', 'no-store');
        res.setHeader('Referrer-Policy', 'no-referrer');
        const { pathname, searchParams: query } = new URL(req.url, 'http://localhost');
        const state = /^(\d{4,5})\.([0-9a-f]{48})$/.exec(query.get('state') ?? '');
        if (req.method !== 'GET' || pathname !== redirect.pathname || !state || +state[1] < 1024 || +state[1] > 65535) {
            res.writeHead(400).end();
            return;
        }
        const target = 'http://127.0.0.1:' + state[1] + '/' + state[2];
        let ticket = '';
        try {
            const code = query.get('code');
            if (code && !query.has('error') && query.get('iss') === 'https://discord.com') {
                const id = await identify(code, config, request);
                if (snowflake(id)) {
                    const handle = randomBytes(16).toString('hex');
                    const key = randomBytes(32).toString('hex');
                    const expires = Math.floor(Date.now() / 1000) + lifetime;
                    await writeFile(join(config.dir, handle + '.ticket'), [expires, id, key].join(' '), { flag: 'wx', mode: 0o600 });
                    ticket = handle + key;
                }
            }
        } catch {
            console.error('Discord verification unavailable');
        }
        res.writeHead(303, { Location: target + '#' + ticket }).end();
    };
}

// Reap abandoned launches, including any left when this process stopped.
async function reap(dir) {
    for (const file of await readdir(dir)) {
        if (!/^[0-9a-f]{32}\.ticket$/.test(file)) continue;
        const path = join(dir, file);
        const info = await stat(path).catch(() => null);
        if (info && Date.now() - info.mtimeMs > lifetime * 1000) await unlink(path).catch(() => {});
    }
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
    const env = process.env;
    const config = {
        dir: env.VIMP_DISCORD_TICKETS, app: env.DISCORD_CLIENT_ID,
        secret: env.DISCORD_CLIENT_SECRET, redirect: env.DISCORD_REDIRECT_URI,
    };
    const handler = callback(config);
    await reap(config.dir);
    setInterval(() => reap(config.dir).catch(() => console.error('Check ticket directory')), 60000).unref();
    createServer((req, res) => handler(req, res).catch(() => res.writeHead(400).end())).listen(8791, '127.0.0.1');
}
