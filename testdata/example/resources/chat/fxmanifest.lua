fx_version 'cerulean'
game 'common'
lua54 'yes'
description 'The text chat for every player, with who joins, leaves and dies'

-- While this resource runs, every player has VI:MP's chat (drawn by the client itself) and the server relays
-- chat lines. Stop it and nobody has chat. A chat of your own: name it chat, or say provide 'chat'.
server_script 'server.lua'
