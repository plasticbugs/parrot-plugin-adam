-- test/adam/state.lua -- for test/adam/mame.sh (LUA=): the ADAM's state at
-- the end of each frame up to STATE_LAST (1800), into STATE_OUT, as the
-- model's -dump writes it: "ADFR", the frame (u32), the Z80's PC SP AF BC
-- DE HL IX IY (u16), the video chip's 8 registers, its 16K and the ADAM's
-- own 64K. test/adam/statecmp.py compares two.
if not _G.statew then
  _G.statew = true
  local last = tonumber(os.getenv("STATE_LAST") or "1800")
  local f = io.open(os.getenv("STATE_OUT"), "wb")
  local st = manager.machine.devices[":u1"].state
  local tms = manager.machine.devices[":tms9928a"]
  local vram = emu.item(tms.items["1/0-3fff"])
  local regs = {}
  for i = 0, 7 do regs[i] = emu.item(tms.items["0/m_Regs[" .. i .. "]"]) end
  local ram
  for k, v in pairs(manager.machine.devices[":ram"].items) do if k:match("m_pointer") then ram = emu.item(v) end end
  local n = 0
  emu.register_frame_done(function()
    n = n + 1
    if not f then return end
    if n > last then f:close(); f = nil; return end
    local r = {}
    for _, k in ipairs({"PC", "SP", "AF", "BC", "DE", "HL", "IX", "IY"}) do r[#r + 1] = st[k].value end
    local rg = {}
    for i = 0, 7 do rg[#rg + 1] = string.char(regs[i]:read(0)) end
    f:write("ADFR", string.pack("<I4", n), string.pack("<I2I2I2I2I2I2I2I2", table.unpack(r)),
            table.concat(rg), vram:read_block(0, 0x4000), ram:read_block(0, 0x10000))
  end)
end
