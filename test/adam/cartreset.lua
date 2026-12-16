-- test/adam/cartreset.lua -- for test/adam/mame.sh (LUA=): a cartridge
-- started as the ADAM starts one, with Cartridge Reset (pressed at frame
-- 2, let go at 4; the model's -mamereset does the same). And MAME's
-- MegaCart banks only by reads of $FFC0-$FFFF, where a 256-bank cart (4 MB)
-- banks by $FF00-$FFFF: a tap does the rest ($FF00-$FFBF) as the cart's
-- hardware does.
if not _G.cartreset then
  _G.cartreset = true
  local space = manager.machine.devices[":u1"].spaces["program"]
  local drv = manager.machine.devices[":"]
  local cart = manager.machine.devices[":cartslot:megacart"]
  local mioc = emu.item(drv.items["0/m_mioc"])
  local game = emu.item(drv.items["0/m_game"])
  local bank = emu.item(cart.items["0/m_activebank"])
  _G.hhg_taps = 0
  _G.hhg_tap = space:install_read_tap(0xff00, 0xffbf, "hhgbank", function(offset, data, mask)
    local hi = (mioc:read(0) >> 2) & 3
    if hi == 3 or (hi == 2 and game:read(0) ~= 0) then
      bank:write(0, offset & 0xff)
      _G.hhg_taps = _G.hhg_taps + 1
    end
  end)
  local field = manager.machine.ioport.ports[":RESET"].fields["Cartridge Reset"]
  _G.hhg_n = 0
  emu.register_frame_done(function()
    _G.hhg_n = _G.hhg_n + 1
    if _G.hhg_n == 2 then field:set_value(1) end
    if _G.hhg_n == 4 then field:set_value(0) end
    if _G.hhg_n % 600 == 0 then print("frame", _G.hhg_n, "taps", _G.hhg_taps) end
  end)
end
