# Bug report 257: Corporal Dask, a stormtrooper at Mos Eisley's range, wore
# the Imperial emblem over his head for Getting Started's Target Practice.
# A giver in a faction's uniform wears its emblem only while all they have
# for you is faction work (the server's "faction" line, core
# giver_marker_line: quests needing a playable faction's standing). Checks
# HubUI.giver_icon and _giver_color:
#  - a stormtrooper with Getting Started work: the quest mark in Getting
#    Started's blue (QuestLines' tint, as any Getting Started giver's);
#  - an Imperial officer with town work: the quest mark, yellow;
#  - an Imperial or Rebel officer with only faction work: their emblem;
#  - a commoner with faction work: the quest mark;
#  - a turn-in, and too-easy work: the mark, whoever's giving it.
#   godot --headless --path game --script res://tests/giver_icon_test.gd
extends SceneTree

const HubUI = preload("res://scenes/hub_ui.gd")
const QuestLines = preload("res://ui/quest_lines.gd")

const TROOPER := "object/mobile/shared_dressed_stormtrooper_m.iff"
const OFFICER := "object/mobile/shared_dressed_imperial_officer_m.iff"
const REBEL := "object/mobile/shared_dressed_rebel_major_human_male_01.iff"
const COMMONER := "object/mobile/shared_dressed_commoner_old_human_female_01.iff"


var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _initialize() -> void:
	var quests := {
		"active": [],
		"ready_givers": PackedStringArray(["Corporal Dask", "Lieutenant Aris Kell", "Imperial Coordinator",
				"Rebel Coordinator", "Ilsa Marn", "Nien Nunb"]),
		"waiting_givers": PackedStringArray(["Colonel Veers"]),
		"easy_givers": PackedStringArray(),
		"giver_lines": {"Corporal Dask": "starter", "Lieutenant Aris Kell": "", "Imperial Coordinator": "faction",
				"Rebel Coordinator": "faction", "Ilsa Marn": "starter", "Nien Nunb": "faction",
				"Colonel Veers": "faction"},
	}
	var ui: Node = HubUI.new()
	var blue := QuestLines.tint_of("starter")
	var dask := HubUI.giver_icon(quests, "Corporal Dask", HubUI.GIVER_READY, TROOPER)
	_check(dask == "quest", "a stormtrooper with Getting Started work: the quest mark (%s)" % dask)
	var dask_color: Color = ui._giver_color(quests, "Corporal Dask", HubUI.GIVER_READY, HubUI.GIVER_COLOR)
	var ilsa_color: Color = ui._giver_color(quests, "Ilsa Marn", HubUI.GIVER_READY, HubUI.GIVER_COLOR)
	_check(dask_color.is_equal_approx(blue) and ilsa_color.is_equal_approx(blue),
			"...in Getting Started's blue, as a plain Getting Started giver's (%s, %s)" % [dask_color, ilsa_color])
	_check(HubUI.giver_icon(quests, "Ilsa Marn", HubUI.GIVER_READY, COMMONER) == "quest",
			"a commoner with Getting Started work: the quest mark")
	var kell := HubUI.giver_icon(quests, "Lieutenant Aris Kell", HubUI.GIVER_READY, OFFICER)
	var kell_color: Color = ui._giver_color(quests, "Lieutenant Aris Kell", HubUI.GIVER_READY, HubUI.GIVER_COLOR)
	_check(kell == "quest" and kell_color.is_equal_approx(HubUI.GIVER_COLOR),
			"an Imperial officer with town work: the quest mark, yellow (%s)" % kell)
	var coordinator := HubUI.giver_icon(quests, "Imperial Coordinator", HubUI.GIVER_READY, OFFICER)
	_check(coordinator == "empire", "an Imperial officer with only faction work: the Empire's emblem (%s)" % coordinator)
	var rebel := HubUI.giver_icon(quests, "Rebel Coordinator", HubUI.GIVER_READY, REBEL)
	_check(rebel == "alliance", "a Rebel officer with only faction work: the Alliance's emblem (%s)" % rebel)
	_check(HubUI.giver_icon(quests, "Colonel Veers", HubUI.GIVER_WAITING, OFFICER) == "empire",
			"...and while their faction work's for later")
	_check(HubUI.giver_icon(quests, "Nien Nunb", HubUI.GIVER_READY, COMMONER) == "quest",
			"faction work from someone out of uniform: the quest mark")
	_check(HubUI.giver_icon(quests, "Imperial Coordinator", HubUI.GIVER_TURNIN, OFFICER) == "quest",
			"a turn-in: the quest mark, uniform or not")
	_check(HubUI.giver_icon(quests, "Imperial Coordinator", HubUI.GIVER_EASY, OFFICER) == "quest",
			"too-easy work: the quest mark")
	_check(HubUI.giver_icon(quests, "Nobody", HubUI.GIVER_READY, TROOPER) == "quest",
			"a giver with no line known: the quest mark")
	ui.free()
	print("giver_icon_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
