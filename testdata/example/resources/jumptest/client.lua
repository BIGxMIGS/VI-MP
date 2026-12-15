-- jumptest, the player's side: each jump the bot announces, its copy here is watched for 1.8 s. PASS: it rose
-- at least MIN_RISE m (the jump can be seen). The jump animation (IS_PED_JUMPING or IS_PED_CLIMBING) is noted apart.

local MIN_RISE = 0.25
local WATCH_MS = 1800

local bot, style = nil, nil
local results = {} -- results[style][kind] = { n, pass, anim, riseSum }
local order = {}

local function say(text)
    print('[jumptest] ' .. text)
    TriggerServerEvent('jumptest:result', text) -- the server prints it and puts it in your chat
end

local function truthy(v) return v == true or (type(v) == 'number' and v ~= 0) end

RegisterNetEvent('jumptest:round', function(b, s, i, total)
    bot, style = b, s
    if not results[s] then
        results[s] = {}
        order[#order + 1] = s
    end
    say(('style %d (%d of %d): watch the bot'):format(s, i, total))
    -- Where we stand and look: the bot may be too far to get our poses (the server sends them within vimp_range
    -- only, and freeroam moves us to the spawn point after the bot first stood in front of us).
    local ped = PlayerPedId()
    local c = GetEntityCoords(ped)
    TriggerServerEvent('jumptest:here', c.x, c.y, c.z, GetEntityHeading(ped))
end)

RegisterNetEvent('jumptest:jump', function(kind, n, height)
    local s = style
    CreateThread(function()
        local p = GetPlayerFromServerId(bot or -1)
        local ped = p ~= -1 and GetPlayerPed(p) or 0
        local r = results[s] and results[s][kind]
        if not r then
            r = { n = 0, pass = 0, anim = 0, riseSum = 0 }
            results[s][kind] = r
        end
        r.n = r.n + 1
        if ped == 0 then
            say(('style %d %s #%d: FAIL (no copy of the bot here)'):format(s, kind, n))
            return
        end
        local base = GetEntityCoords(ped, true, false).z
        local top, anim = base, false
        local t0 = GetGameTimer()
        while GetGameTimer() - t0 < WATCH_MS do
            if DoesEntityExist(ped) then
                local z = GetEntityCoords(ped, true, false).z
                if z > top then top = z end
                if truthy(IsPedJumping(ped)) or truthy(IsPedClimbing(ped)) then anim = true end
            end
            Wait(0)
        end
        local rise = top - base
        local pass = rise >= MIN_RISE
        if pass then r.pass = r.pass + 1 end
        if anim then r.anim = r.anim + 1 end
        r.riseSum = r.riseSum + rise
        say(('style %d %s #%d: %s, rose %.2f of %.2f m, jump animation %s'):format(s, kind, n, pass and 'PASS' or 'FAIL',
            rise, height or 0, anim and 'yes' or 'no'))
    end)
end)

RegisterNetEvent('jumptest:done', function(why)
    say('summary (PASS = rose ' .. MIN_RISE .. ' m or more; anim = jump animation seen):')
    for _, s in ipairs(order) do
        local parts = {}
        for _, kind in ipairs({ 'standing', 'walking', 'running' }) do
            local r = results[s][kind]
            if r and r.n > 0 then
                parts[#parts + 1] = ('%s %d/%d (anim %d, avg rise %.2f m)'):format(kind, r.pass, r.n, r.anim, r.riseSum / r.n)
            end
        end
        say(('style %d: %s'):format(s, table.concat(parts, ' | ')))
    end
    results, order = {}, {}
end)
