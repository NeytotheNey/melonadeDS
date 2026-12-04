-- description: test helper: walks the player into the nearest visible wild Pokémon (reads the payload's state), then presses A through the battle (Fight, first move, text)
local S = 0x023C0000
local r16, r32 = melon.mem.read16, melon.mem.read32
local function s16(v) return v >= 0x8000 and v - 0x10000 or v end
local inBattle = 0
function on_frame()
  local state = melon.game.state()
  if state == "battle" or state == "text" and inBattle > 0 then
    inBattle = inBattle + 1
    if inBattle % 40 == 0 then melon.input.press(melon.KEY.A) end
    if state == "battle" then return end
  elseif state ~= "text" then
    inBattle = 0
  end
  if melon.frame() < 300 or state ~= "field" then return end
  if r32(S + 0x64) > 0 then return end -- one battle is enough
  local px, pz = s16(r16(S + 0x58)), s16(r16(S + 0x5A))
  local active, best, bx, bz = r16(S + 0x74), 1e9, nil, nil
  for slot = 0, 7 do
    if active & (1 << slot) ~= 0 then
      local x, z = s16(r16(S + 0x90 + slot * 2)), s16(r16(S + 0xA0 + slot * 2))
      local d = math.abs(x - px) + math.abs(z - pz)
      if d < best then best, bx, bz = d, x, z end
    end
  end
  if not bx then return end
  local K = melon.KEY
  if bx ~= px and (bz == pz or math.abs(bx - px) >= math.abs(bz - pz)) then
    melon.input.press(bx < px and K.LEFT or K.RIGHT)
  else
    melon.input.press(bz < pz and K.UP or K.DOWN)
  end
end
