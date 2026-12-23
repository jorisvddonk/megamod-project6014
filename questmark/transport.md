# QUESTMARK-OPTIONS-HEADER

    {
      "questmark-spec": "1.0",
      "initial-state": "start",
      "initial-context": {
        "transport_whats_up_disabled": 0,
        "transport_cargo_disabled": 0,
        "transport_schedule_disabled": 0
      },
      "options": {
        "no_link_behaviour": "loopback_to_options",
        "emit_on": "end_of_line",
        "strip_leading_newlines": true
      }
    }

# start

`4 randInt "greeting" setContext`
`"greeting" getContext 0 eq jgz { "Howdy, partner! This is your generic,\nfriendly neighborhood transport freighter." emit }`
`"greeting" getContext 1 eq jgz { "How nice of you to drop by\nthe life of a freighter captain sure can use some surprises. " emit }`
`"greeting" getContext 2 eq jgz { "Well, hola! Anything a poor, humble freighter can do for you?" emit }`
`"greeting" getContext 3 eq jgz { "Hello, captain. A slow, tardy, disinteresting, disintegrating,\nrusty, musty and dusty transport ship salutes you." emit }`

* What's up right now, freightmaster? `"transport_whats_up_disabled" propGet 0 eq`
  `"TRANSPORT_SHIP_0_STATUS" propGet 0 eq jgz { "curStarIndex" 1 eq jgz { 3 randInt "r" setContext "r" getContext 0 eq jgz { "Loading cargo for the next run. You wouldn't happen to have\nany splatter holo-vids to spare? It's gonna be a loooong trip." emit } "r" getContext 1 eq jgz { "Still packing up the shipment.\nThe containers would be coming up quite nicely\nif it just wasn't for those darn cargo cyborgs that\n'are supposed replace human workforce any time now'. \nMan, I hate those cyborgs!" emit } "r" getContext 2 eq jgz { "Waiting for departure. \nDid you know that you can actually see the\nNew Great Wall when the Earth is in just the right angle\nand if you squint real hard?" emit } } "curStarIndex" 1 eq jz { 2 randInt "r" setContext "r" getContext 0 eq jgz { "Wow-whee. It's time for some R&R when the boys have unloaded the cargo." emit } "r" getContext 1 eq jgz { "Unloading the containers and chilling.\nWe've been planet-hopping for kicks..." emit } } "curStarIndex" 17 eq jgz { 2 randInt "r" setContext "r" getContext 0 eq jgz { "Too bad the R&R at Procyon means staring at endless flats of crystalline dust\nand reading the highly entertaining Philosophic Book of Bzzbezzu Kzaaz." emit } "r" getContext 1 eq jgz { "One thing I tell you, it's pretty hard to find souvenirs down there." emit } } }`
  `"TRANSPORT_SHIP_0_STATUS" propGet 1 eq jgz { 2 randInt "r" setContext "r" getContext 0 eq jgz { "Great news! \nThe writing's on the wall!\nThe world is holding it's breath in awe!\nPkunk droppings are hitting the fan in heaps!\nThe freight run has started! We are leaving for hyperspace!" emit } "r" getContext 1 eq jgz { "All aboard! This freight train has started!\nFor the next couple of weeks hang tight to your underwear\nit's going to be the slowest trip in the history!" emit } }`
  `"TRANSPORT_SHIP_0_STATUS" propGet 2 eq jgz { 2 randInt "r" setContext "r" getContext 0 eq jgz { "We're making a good headway. The freight is safe and sound." emit } "r" getContext 1 eq jgz { "This hyperspace crap always makes me nauseous.\nBut dogs bark and caravan goes on." emit } }`
  `"TRANSPORT_SHIP_0_STATUS" propGet 3 eq jgz { 2 randInt "r" setContext "r" getContext 0 eq jgz { "We're making a good headway. The freight is safe and sound." emit } "r" getContext 1 eq jgz { "This hyperspace crap always makes me nauseous.\nBut dogs bark and caravan goes on." emit } }`
  `"TRANSPORT_SHIP_0_STATUS" propGet 4 eq jgz { 2 randInt "r" setContext "r" getContext 0 eq jgz { "We're getting close to our port of call." emit } "r" getContext 1 eq jgz { "Oh man, don't keep us waiting! Can't you see\nhow close we are to our destination, vacation and elation?" emit } }`
  `"transport_whats_up_disabled" 1 propSet`
  `"start__options" goto`

* Got something interesting in those containers? `"transport_cargo_disabled" propGet 0 eq`
  `"Among others..." emit`
  `12 randInt "c" setContext`
  `"c" getContext 0 eq jgz { "Highly refined petro-chemical products.\nDid you know we're going to run out of this stuff\nin, like, 50 years or so?" emit }`
  `"c" getContext 1 eq jgz { "Flintlocks, Ovaltine, rubber overalls and cryogenized mutton\ndon't ask." emit }`
  `"c" getContext 2 eq jgz { "Assorted anti-matter weaponry, a selection of mass-drivers, \ncontainerful of pulse rifles, finest subrepeating blasters, \nfifty crates of gamma-ray mines, and one phase transit cannon.\n...Wanna try?" emit }`
  `"c" getContext 3 eq jgz { "Earthen silicon and crystal materials for\nsome egg-head researchers to spend their nights on." emit }`
  `"c" getContext 4 eq jgz { "Vaporware, baby.\nVaporware from the factories of Treedirelms!" emit }`
  `"c" getContext 5 eq jgz { "Fuel supplies of various flavors." emit }`
  `"c" getContext 6 eq jgz { "Cultural artefacts and rarities from Earth.\n20th century land-based sport cars and\npine trees have been fetching top prices of late!" emit }`
  `"c" getContext 7 eq jgz { "Tons of precious and not-so precious metals." emit }`
  `"c" getContext 8 eq jgz { "Fusion lanterns, exotic fruits, electrobinoculars\nand adhesives. Most importantly, adhesives!" emit }`
  `"c" getContext 9 eq jgz { "A very large arboreal herd animal.\n(Chopped up.)" emit }`
  `"c" getContext 10 eq jgz { "Vacuum-packed insurance salesmen\nprepared to take over the world." emit }`
  `"c" getContext 11 eq jgz { "Weather computers, holocorders, artificial intelligences\nall that cheap, mass-produced Sino-Japanese crap." emit }`
  `"transport_cargo_disabled" 1 propSet`
  `"start__options" goto`

* Tell me about your schedule in general. `"transport_schedule_disabled" propGet 0 eq`
  `2 randInt "s" setContext`
  `"s" getContext 0 eq jgz { "We follow the standardized alliance freight schedule:\nFreight convoys start from Sol to Procyon on\n7th, 14th, 21st and 28th days of the month,\nunless, of course, there already is a convoy underway.\nAs the Pkunk say\nDon't put all your eggs in the same astral basket and so on. " emit }`
  `"s" getContext 1 eq jgz { "The exciting life of a freighter captain consists of\nfour important dates: The 7th, 14th, 21st and 28th.\nEvery month, year after year, millennia after millennia\nwe start from Sol and end up in Procyon.\nYessir, we're as regular as Arcturian mega-clockwork!\nThere's a catch though: We have to hear that\nthe last convoy has arrived safely before we start a new one.\nWho knows, there might be some\ngrand master planet eaters lurking just around the corner\nwaiting for some convoys to feed on." emit }`
  `"transport_schedule_disabled" 1 propSet`
  `"start__options" goto`

* Have a safe trip. You guys are the backbone of our fleet! `"BATTLE_SEGUE" 0 propSet` `"p6014-voice.ogg" "Yeah, right, mr. Shiny Precursor Vessel..." npcPhrase` `exit`
