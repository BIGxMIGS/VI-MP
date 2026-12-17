import assert from 'node:assert/strict';
import { once } from 'node:events';
import { mkdtemp, readFile, readdir, rm } from 'node:fs/promises';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';
import { callback } from './callback.mjs';

test('only a checked Discord response can issue a ticket', async t => {
    const dir = await mkdtemp(join(tmpdir(), 'vimp-oauth-'));
    const path = '/vimp/discord/7788/callback';
    const config = { dir, app: '111111111111111111', secret: 'fixture', redirect: 'https://example.org' + path };
    const calls = [];
    const handler = callback(config, async (url, options) => {
        calls.push(url);
        if (url.endsWith('/token')) {
            if (options.body.get('code') !== 'valid') return new Response(null, { status: 400 });
            return Response.json({ access_token: 'fixture', scope: 'identify' });
        }
        if (options.headers.Authorization !== 'Bearer fixture') return new Response(null, { status: 401 });
        return Response.json({ id: '222222222222222222' });
    });
    const server = createServer(handler).listen(0, '127.0.0.1');
    await once(server, 'listening');
    t.after(async () => {
        server.close();
        await rm(dir, { recursive: true });
    });
    const base = 'http://127.0.0.1:' + server.address().port + path;
    const nonce = 'a'.repeat(48);
    const launch = base + '?state=52100.' + nonce + '&iss=https://discord.com';
    const get = url => fetch(url, { redirect: 'manual' });
    const target = 'http://127.0.0.1:52100/' + nonce + '#';
    assert.equal((await get(base + '?state=bad')).status, 400);
    assert.equal((await get(launch + '&error=access_denied')).headers.get('location'), target);
    assert.equal((await get(launch.replace('discord.com', 'other.example') + '&code=valid')).headers.get('location'), target);
    assert.equal(calls.length, 0);
    assert.equal((await get(launch + '&code=invalid&id=333333333333333333')).headers.get('location'), target);
    assert.deepEqual(await readdir(dir), []);
    const reply = await get(launch + '&code=valid&id=333333333333333333');
    assert.equal(reply.status, 303);
    const location = reply.headers.get('location');
    assert.ok(location.startsWith(target));
    const ticket = location.slice(target.length);
    assert.match(ticket, /^[a-f0-9]{96}$/);
    const file = await readFile(join(dir, ticket.slice(0, 32) + '.ticket'), 'utf8');
    const [expiry, id, key] = file.split(' ');
    assert.equal(id, '222222222222222222');
    assert.equal(key, ticket.slice(32));
    assert.ok(+expiry > Date.now() / 1000 && +expiry <= Date.now() / 1000 + 300);
    assert.equal(calls.at(-1), 'https://discord.com/api/v10/users/@me');
});
