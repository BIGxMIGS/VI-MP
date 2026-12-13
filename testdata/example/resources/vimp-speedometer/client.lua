-- vimp-speedometer, client side: while the player drives (or rides, with Config.Passengers), the vehicle's speed,
-- which way it goes, its top speed and its health go to the page every Config.UpdateMs. GTA VI has no natives for
-- the revs or the gear, so the page works them out from the speed like an automatic gearbox.

local function setup()
	SendNUIMessage({
		type = 'setup',
		units = Config.Units == 'mph' and 'mph' or 'kmh',
		position = Config.Position or 'bottom-right',
		offsetX = tonumber(Config.OffsetX) or 40,
		offsetY = tonumber(Config.OffsetY) or 40,
		scale = tonumber(Config.Scale) or 1.0,
		accent = Config.Accent or '#ff4f8b',
	})
end

local function vehicleOf(ped)
	if ped == 0 or IsEntityDead(ped) then return 0 end
	local veh = GetVehiclePedIsIn(ped, false)
	if not veh or veh == 0 then return 0 end
	if not Config.Passengers and GetPedInVehicleSeat(veh, -1) ~= ped then return 0 end
	return veh
end

CreateThread(function()
	setup()
	local shown, every = false, math.max(30, tonumber(Config.UpdateMs) or 60)
	local lastVeh = 0
	while true do
		local veh = vehicleOf(PlayerPedId())
		if veh ~= 0 and not IsScreenFadedOut() then
			if veh ~= lastVeh then
				lastVeh = veh
				-- What the game says of this car's health, once, for whoever tunes the bars (F8 / the log).
				print(('speedometer: vehicle %s, engine %s, body %s, top speed %s m/s'):format(tostring(veh),
					tostring(GetVehicleEngineHealth(veh)), tostring(GetVehicleBodyHealth(veh)), tostring(GetVehicleEstimatedMaxSpeed(veh))))
			end
			local along = GetEntitySpeedVector(veh, true)  -- the vehicle's own axes: y is forwards
			SendNUIMessage({
				type = 'car',
				speed = GetEntitySpeed(veh),
				forward = along and along.y or 0.0,
				top = GetVehicleEstimatedMaxSpeed(veh),
				engine = GetVehicleEngineHealth(veh),
				body = GetVehicleBodyHealth(veh),
				model = GetEntityModel(veh),
			})
			shown = true
			Wait(every)
		else
			if shown then
				shown = false
				SendNUIMessage({ type = 'hide' })
			end
			Wait(250)
		end
	end
end)

-- The page loads after the first message may have gone: it asks again.
RegisterNUICallback('ready', function(_, cb)
	setup()
	cb({})
end)
