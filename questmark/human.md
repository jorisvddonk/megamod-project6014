# QUESTMARK-OPTIONS-HEADER

    {
      "questmark-spec": "1.0",
      "initial-state": "start",
      "initial-context": {},
      "options": {
        "no_link_behaviour": "loopback_to_options",
        "emit_on": "end_of_line",
        "strip_leading_newlines": true
      }
    }

# start

`"BATTLE_SEGUE" 0 propSet`

`"HUMAN_VISITS" propGet 0 eq jgz { "Greetings. This is captain Duncan of star cruiser Vanguard.\nHow can we be of assistance?" emit }`
`"HUMAN_VISITS" propGet 1 eq jgz { "Hello, captain. Welcome back to home turf.\nAnything we can assist you with?" emit }`
`"HUMAN_VISITS" propGet 2 eq jgz { "Well, look who's back? Good to see you, Captain!" emit }`

* `@once` Got any hot news from this side of the galaxy? `"HUMAN_NEWS" propGet "hn" setContext` `"hn" getContext 0 eq jgz { "Not much, mainly patrolling the quadrant\nand escorting trade ships in case some Kohr-Ah show up.\nPersonally, I wish the Alliance allocated more tasks for our fleet.\nThe long range of our missiles would complement the\ndevastating capabilities of Avatar ships nicely!" emit }` `"hn" getContext 1 eq jgz { "There's some buzz in the air, captain.\nLast week we lost contact with a cruiser returning\nfrom an escort expedition to Corvi. The last we heard of her\nwas routine radio traffic near Tauri constellation.\nAfter that, she just vanished. No distress signal, no nothing.\nMaybe it's just a malfunction, but I don't know...\nThe HQ has sent a patrol to investigate, it's still enroute." emit }` `"hn" getContext 2 eq jgz { "The patrol that was sent after the missing cruiser\nfound no signs of the ship.\nSome say the Kohr-Ah jumped them, but I'm not sure\nUsually those black bastards have given us plenty of time\nto call for back-up.\nYou see, they still act like they had\nthe same power as in the bad old days.\nFull frontal attacks, guns blazing. So full of it.\nIf you ask me, I think it was someone else\nlike someone with a cloaking device." emit }` `"hn" getContext 3 eq jgz { "Things have quieted down quite a bit.\nLately we've just been sitting idle,\nwaiting for an assignment to Betelgeuse." emit }` `"hn" getContext 4 eq jgz { "Twiddling thumbs, babysitting cargo ships.\nNot much has happened in the past few days." emit }` `"hn" getContext 4 eq jgz { 4 "HUMAN_NEWS" propSet }` `"hn" getContext 4 eq not jgz { "hn" getContext 1 + "HUMAN_NEWS" propSet }` `"start__options" goto`

* `@once` You wouldn't happen to have any extra fuel with you? We're running pretty lean. `"HUMAN_FUEL_INFO" propGet "hf" setContext` `"hf" getContext 0 eq jgz { "I'm sorry, captain, but the sheer volume of your Explorer ship\nmakes it pretty pointless to transfer from our limited reserves." emit }` `"hf" getContext 1 eq jgz { "Regrettably your vessel is way too big for our fuel to be of any real help." emit }` `"hf" getContext 2 eq jgz { "Oh, come on! The whole tank of this cruiser\nwouldn't move that barge of yours an inch." emit }` `"hf" getContext 2 eq jgz { 0 "HUMAN_FUEL_INFO" propSet }` `"hf" getContext 2 eq not jgz { "hf" getContext 1 + "HUMAN_FUEL_INFO" propSet }` `"start__options" goto`

* `@once` `0 "HUMAN_NUKES_DONE" propGet eq` [Would you have some old nukes to spare?](#nukes)

* Keep up the good work, guys. See you later! `"BATTLE_SEGUE" 0 propSet` `"HUMAN_VISITS" propGet "hv" setContext` `"hv" getContext 0 eq jgz { "Until next time." emit }` `"hv" getContext 1 eq jgz { "You better watch your back, it's still pretty hostile out there." emit }` `"hv" getContext 2 eq jgz { "Take care, captain." emit }` `"hv" getContext 2 eq jgz { 1 "HUMAN_VISITS" propSet }` `"hv" getContext 2 eq not jgz { "hv" getContext 1 + "HUMAN_VISITS" propSet }` `exit`

# nukes

...Are you serious?

* Dead serious. `1 "HUMAN_NUKES_DONE" propSet` `"Hmm... Yeah. Why not?\nWhy not give you some military-grade nuclear missiles,\nface a court martial, get demoted, lose my job,\nand die in a gutter somewhere in eastern Kansas!" emit` `"start__options" goto`

* Just horsing around! Lighten up, buddy! `1 "HUMAN_NUKES_DONE" propSet` `"Hmm. These are no laughing matters. We're still in a state of war, you know." emit` `"start__options" goto`
