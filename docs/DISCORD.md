# Discord identifiers before admission

A server resource can ask for a verified Discord user ID as soon as a player connects.
A user ID identifies an account. Only a trusted guild lookup can say which roles it holds.

~~~lua
AddEventHandler('playerConnecting', function(_, setKickReason)
    local identifier = GetPlayerIdentifierByType(source, 'discord')
    if not identifier then
        setKickReason('This server needs Discord. Check your launcher settings and authorize in the browser.')
        CancelEvent()
        return
    end
    local userId = identifier:sub(9) -- keep the snowflake as a string
    -- Look up userId in your guild using a server-side resource.
    -- For an asynchronous check use deferrals and deny on failure.
end)
~~~

This example requires a verified account only. The role check belongs to your resource. Keep guild and
role IDs on the server and check current membership each time. Never give a player staff permissions
based on a name, a user ID sent by a client script or an old cached role after a failed lookup.

## What a player sees

Start with the launcher or `vimp play`. For a participating server, VI:MP opens Discord's authorization
page in the default browser. Check the account and the community application. Discord can reuse previous
consent for `identify` with `prompt=none`. Browser sign-in or approval may still be required. This is the
browser's Discord account, which may differ from the desktop app. There is no code to copy.

Decline to continue without an identifier. Closing the tab can leave the launcher waiting up to two
minutes. Discord set to *Private* or *Off* in the launcher skips the request entirely. An older client,
an unconfigured server, a failed verification or an expired ticket also yields `nil`. The resource decides
whether to admit that player. Relaunch to obtain a new ticket.

## Set up a server

1. Choose one canonical host players join, for example `play.example.org:7788`. Use a Discord OAuth2
   application for this community. Register the exact HTTPS redirect
   `https://play.example.org/vimp/discord/7788/callback`. The launcher uses the join host, HTTPS port 443
   and the game port in the path. An IP address or alias needs its own matching registration and certificate.
2. Create an empty private local directory outside the web root and resources for this server alone.
   Only the callback and game server accounts should have read, write and delete access. On Windows use
   NTFS permissions. Set `VIMP_DISCORD_TICKETS` to its absolute path for both processes before startup.
3. For the **callback process only**, set `DISCORD_CLIENT_ID`, `DISCORD_CLIENT_SECRET` and
   `DISCORD_REDIRECT_URI`. Run `node examples/discord/callback.mjs` with Node 22 or newer. It listens
   on `127.0.0.1:8791`. Reverse proxy only the registered path to it, preserving path and query.
   Disable request URL and response header logging for this route. Rate limit it and protect the secret.
   Use one callback instance per game server, on distinct local ports if sharing a machine.
4. In `server.cfg` put `sets discord_application "YOUR_APPLICATION_ID"` with the same public numeric
   application ID and ensure your resource. Leave the secret out of the cfg. Start the server with
   `--cfg server.cfg`. Check `/info.json` for the public ID under `vars`.
5. Try approving, declining and reconnecting with two different accounts. Check the temporary source in
   `playerConnecting` and the assigned source in `playerJoining`. Check that the account missing the role
   cannot join a role-gated server. The example callback has an offline test in
   `node --test examples/discord/callback.test.mjs`.

## Trust and lifetime

The launcher creates a fresh loopback port and random 192-bit nonce for OAuth state. It opens only
`https://discord.com/oauth2/authorize`. The example callback checks the issuer, exchanges the code
with Discord and uses [Get Current User](https://docs.discord.com/developers/resources/user#get-current-user)
with [identify](https://docs.discord.com/developers/topics/oauth2). It creates no web login session.
The callback returns the ticket in a URL fragment to the loopback listener. The launcher validates the
nonce, clears the fragment and passes the ticket to the game through the child process environment.

To integrate the callback into an existing panel, issue 16 random bytes for the handle and 32 independent
random bytes for the key, both lowercase hex. Create `<handle>.ticket` exclusively with the exact ASCII
content `<expiry> <userId> <key>`, no final newline. Expiry is Unix seconds, at most 300 seconds ahead.
Redirect to `http://127.0.0.1:<port>/<nonce>#<handle><key>` using only a validated `port.nonce` from state.
On refusal return an empty fragment. Remove abandoned files after expiry.

The [HELLO proof](PROTOCOL.md#discord-proof) binds the ticket to the game session. The server checks the
MAC and removes the record before exposing the ID. A replay after redemption cannot authenticate. The
file directory is a trust boundary. Anyone able to write it can mint identities. A compromised PC can
steal a ticket, and an on-path attacker can race the original UDP packet before redemption. The proof
does not encrypt the connection. A Discord identifier is never substituted for the VI:MP license.
