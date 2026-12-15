-- basic-gamemode: hands config.lua to spawnmanager once the world is up, and turns its auto-respawn on.
-- With Config.spawn and Config.model both nil it does nothing: players stay where VI:MP put them.

local function worldUp()
    local ped = PlayerPedId()
    return ped ~= 0 and not GetIsLoadingScreenActive() and IsScreenFadedIn()
end

CreateThread(function()
    if not Config.spawn and not Config.model then return end
    local point = nil
    if Config.spawn then
        point = {
            x = Config.spawn.x, y = Config.spawn.y, z = Config.spawn.z,
            heading = Config.spawn.heading or 0.0, model = Config.model,
        }
    else
        point = { model = Config.model }  -- spawnmanager keeps the player where they are and changes the body
    end
    -- The world must be up, and VI:MP's own placement (vimp_spawn, 3 s after that) done.
    local since = nil
    while true do
        if worldUp() then
            since = since or GetGameTimer()
            if GetGameTimer() - since > 5000 then break end
        else
            since = nil
        end
        Wait(250)
    end
    exports.spawnmanager:setAutoSpawnCallback(function()
        exports.spawnmanager:spawnPlayer(point)
    end)
    if Config.respawn then
        exports.spawnmanager:setAutoSpawn(true)  -- spawns now, and again after each death
    else
        exports.spawnmanager:spawnPlayer(point)
    end
end)
