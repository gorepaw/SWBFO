[done, needs a client release] first objective for landspeeder quest isnt working, cannot "salvage destroyed engine"
  -> claude: it worked only from inside the model (10 m across, used within 3 m of its middle); see the engine note below.
[done, needs a client release] desert swoopers lacking red aggro chevron
  -> claude: they were your No Respect! quest's targets, which wore the quest-colored objective chevron; it's now red when the target will fight you.
[done, needs a client release] was able to open loot window while dead
  -> claude: dead, nothing opens (loot, talk, terminals, quest objects) and what was open closes.
[done, live on the server] liscence should not be required to gain exp for professions that are just weapon and armor types. that was why those ones are supposed to not have their first perk until lv 5. currently no weapon or armor exp can be gained it seems.
  -> claude: weapon/armor never needed a licence; the dedicated server (the VPS) wasn't loading professions/ at all, so no one there earned any profession xp. It now loads professions, specialists, crafting and world vehicles like a locally hosted game does.
[done, live on the server] i dont seem to be able to learn a level 1 squad leader perk, pressing the button in the interface just does nothing
  -> claude: same cause: without professions loaded the server dropped perk requests silently.
[done, needs a client release] minimap on polis massa ground battle seems like its shiffted a bit to the south of where it should be
  -> claude: the image was placed a fifth too big (so it read further off the further you were from the middle); fitted again to the map's own walls seen from above.
[done, needs a server deploy] stormtroopers in polis massa ground battle have bare arms
  -> claude: bots in stormtrooper plates had one arm piece at most (Galaxies' chest has no sleeves); now they wear the set's biceps, bracers and gloves (and a recipe's belt or bracers count where they're worn).
[done, needs a client release] combat speeder in polis massa ground battle the camera is too close i cant see
  -> claude: ground vehicles' cameras now sit as far back and high as Battlefront's own numbers say (the speeder's 10 m back, 3 m up; it was 7.5 m). Say if it's still too close.
[question] sometimes in ground battles the bots do this weird walf where they earent really stepping with their legs
  -> claude: is it when they move slowly (they play a half-strength run, which looks like a shuffle), or when they strafe sideways while shooting (the legs turn at most 70 degrees, so the feet slide)? Battlefront has walk clips I can add for the slow case.
[done, needs a server deploy + client release] in polis massa ground battle one of the catwalk doors opens but wont let me step through, is it maybe supposed to not open all the way?
  -> claude: the radar building's door (south-west) had a vehicle-only wall over its doorway that our exporter made block everyone: Battlefront's collision MASK is now read. Every Battlefront map was exported again; launchers redo their Battlefront exports after updating.
[done, needs a server deploy + client release] at the end of a ground battle it has a countdown for next match, but then it actually kicks you back out to the open world. have it actually q up another match, and add a button for ejecting yourself to the terminal
  -> claude: at the end you go straight on to the next battle of the same queue (chosen and loading while the results show); press the interact key on the results to go back to the terminal instead (Leave Match in the pause menu still works too).
[done, needs a server deploy] instead of having armor exp go all or nothing to whatever has the most pieces, lets split it proportionally based on how many slots are filled with what
  -> claude: hits' armor experience is shared by the pieces worn: 2 light pieces and 3 of clothing give Light Armor two fifths and Unarmored three. (Your combat level still counts the armor most of your pieces are.)
[done, needs a client release] rodians and mon calimari have messed up arms in character creator and ingame
  -> claude: what's worn (clothes, armor, hair) was bound to the body's bones by number, and a Rodian's or Mon Calamari's skeleton numbers them otherwise (antennae, fewer face bones): their clothes were pulled apart at the arms. Now bound by the bones' names. (The Mon Calamari's thick forearms are their fins: Galaxies' own.)
[done, needs a client release] i want the "e to interact" for npc's and terminals to be based off of where im pointing instead of whats near me, to make it easier when two things are close together
  -> claude: of what's in reach, the interact key (and its prompt) takes the one you're looking at; among two terminals, two trainers or two vendors side by side too. A screen that's open stays open while you look around.
[done, needs a server deploy + client release] none of our cool new profession missions are showing up on the terminals
  -> claude: the terminals never asked for them: a specialized terminal said 'coming soon' and the contracts were only in the datapad (Ask for work). Now every mission terminal lists its contracts after its missions (a bounty terminal's marks, a general one's contraband runs, ...); accepting one puts it in the datapad's Contracts.
[done, needs a server deploy] Trehla Keelo is facing a wall, turn her around
  -> claude: turned round (yaw 120 to 300).
[done, needs a server deploy + client release] i had to clip inside the giant engine part tofor the use button to work, can we use a smaller engine junk model? i dont really like having a giant noncollidable piece of junk i need to go inside of to complete a quest
  -> claude: the engine part is now a small engine prop (prp_engine, about 1 m), not the Lucky Despot's 10 m debris.
[done, needs a client release] incoming transmission window needs to move down a tad so it doesnt overlap other top left corner stuff. a lot of the time its fine but sometimes its not.
  -> claude: moved down 40 (it starts under where it did). Say if it still meets something, and what.
[done, needs a server deploy + client release] is the big empty circle with quest parts and quest tuskens supposed to be a tusken village we never placed the structures for?
  -> claude: a Tusken village now stands in it, round the Tusken Zealots' camp: six tents in a ring round a fire pit, campfires, banners, bones and a dewback (Galaxies' Tatooine props; game/hubs/legacy/sites/tatooine.ini).
[done, needs a client release] third speeder part didnt disapear after taking like the first two, and the fourth, broken down speeder, the model doesnt appear
  -> claude: the client kept each quest object by quest and index, and every step's first object is index 0: the speeder (step 4, 95 m from the bike) took over the bike's model and spot. Each object is now kept by its spot too.
[done, needs a server deploy] i like the incoming transmission window we built, once we move it down so it doesnt overlap, lets be more consistent in using it for things like quest completion, like han talked to me after finishing speeder quest but it was in a different format
  -> claude: a quest's closing words (its Done) now come through the comm window: from DoneFrom if the quest sets it, else whoever last spoke over the comm in it (Han, for the speeder), else its giver. The 'Quest complete (+rewards)' line stays a notice.
[done, needs a client release] what is the level in the top left supposed to be referring to? im at 4 carbine 2 unarmored but its still at 1
  -> claude: your combat level: the higher of your primary weapon's and your armor's profession levels. Your client is the release from before the 8x curve, so it shows Carbines 4 where the server has 365 XP = level 1; the next client release shows the same as the server.
[done, needs a client release] since we can only do one quest for the mayor at a time lets have it boot us from the convo when we pick one
  -> claude: taking a quest from a person closes the talk; a mission terminal's list stays open for more.
[done, needs a client release] when inside the ground combat building looking out the door, the stairs and "patio" including the giant yellow ball thing dont render, they pop in when i step outside
  -> claude: (the mayor's house) a building's outside was hidden whole while you were in its rooms; now only the shell round the rooms is: its stairs, patio and the ball stay drawn. Goes for every building with rooms.
[done, needs a server deploy] there is a vendor buried in the ground clipped into the "patio" mentioned above at the ground combat building.
  -> claude: Mos Eisley Gear & Supplies stood where the mayor's patio floor has a gap, so on the ground under it; moved 2 m onto the patio (7.5 m up, as the mayor).
[done, needs a client release] at a shop with many categories, excess categories are going out the bounds of the window instead of being a new line or something
  -> claude: the category buttons wrap onto a second row (shops and quartermasters).
[done, needs a client release] in a shop the tooltip for a piece of armor doesnt say what armor class it is.
  -> claude: the client never got an item's armor class; it does now, and the tooltip says Light / Medium / Heavy Armor.
[done, needs a server deploy] Niko for a quest is located inside a building/courtyard i cant actually access except by talking to him through a wall
  -> claude: he stood in a moisture harvester's walled yard; moved onto the street east of it (3535 -4783).
[done, needs a client release] Weapon image in bottom left corner is still very faint
  -> claude: drawn opaque and lightened (the panel's alpha times the model's dark texture left it faint). Say if it's still too faint.
[done, needs a client release] Quest marker for swoop gang in "respect" quest is too low, the mobs are way up on that hill
  -> claude: a waypoint's floor was looked for from 30 m over you down; the hilltop was higher, so it landed under it. Now from over the terrain there too.