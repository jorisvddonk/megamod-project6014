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

`"SYREEN_MET" propGet 0 eq jgz { "p6014-voice.ogg" "Captain, welcome to Gaia. I am Admarelle Briella\nresponsible for foreign affairs\nand first contact for visitors to our beautiful world.\nIt is our pleasure to finally invite you to our\nplanet surface. Make yourself comfortable." npcPhrase "SYREEN_MET" 1 propSet }`
`"SYREEN_MET" propGet 0 eq jz { "p6014-voice.ogg" "Again we welcome you to our Gaia, Captain.\nMake yourself at home." npcPhrase }`
`"BATTLE_SEGUE" 0 propSet`

* [Great! Got anything to drink?](#hospitality) `"syreen_choice" "drink" setContext`
* [I don't actually see any seats...](#hospitality) `"syreen_choice" "seats" setContext`
* [Thank you for your hospitality, Briella. It's wonderful to be be here.](#hospitality) `"syreen_choice" "thanks" setContext`
* [Thanks, but I'll stand. This won't take long.](#hospitality) `"syreen_choice" "stand" setContext`

# hospitality

`"syreen_choice" getContext "drink" eq jgz { "p6014-voice.ogg" "Captain. We do not consume ethanol-based fluids on Gaia.\nWe like to remain fully conscious of and connected to our environment.\nBesides, we don't usually have any problems relaxing.\nWhat can I do for you otherwise?" npcPhrase }`
`"syreen_choice" getContext "seats" eq jgz { "p6014-voice.ogg" "We find the lotus position works, Captain, among others\nproviding you are as limber as we are.\nRegardless, What can I do for you?" npcPhrase }`
`"syreen_choice" getContext "thanks" eq jgz { "p6014-voice.ogg" "The pleasure is ours, Captain. Now, what can I do for you?" npcPhrase }`
`"syreen_choice" getContext "stand" eq jgz { "p6014-voice.ogg" "As you wish, Captain. What can I do for you?" npcPhrase }`

* [We're searching for missing Shofixti Scouts. Is there any assistance you can provide?](#ask_search)
* [Wow, where do I start...ahem, I mean for a start, where do I get refuelled around here?](#ask_refuel)
* [That's all for now, Briella. Until next time.](#exit_conversation)

# ask_search

`"p6014-voice.ogg" "We do know of your quest, Captain, but there is little we can do for you\nin the way of information. Our Penerator vessels are confined to our\nsphere of influence for their own safety.\nSpace is still hostile at this time Captain.\nBut there are other ways we can assist.\nStop by our starbase Captain and you can refuel." npcPhrase`

`"ready" 0 setContext`
`0 freeEscortSlots gt jgz { "ready" 0 setContext clockGetYearOffset "SYREEN_SHIP_YEAR" propGet - "yd" setContext "yd" getContext 0 gt jgz { "ready" 1 setContext } "yd" getContext 0 eq jgz { clockGetMonth "SYREEN_SHIP_MONTH" propGet - "md" setContext "md" getContext 0 gt jgz { "ready" 1 setContext } "md" getContext 0 eq jgz { clockGetDay "SYREEN_SHIP_DAY" propGet - "dd" setContext "dd" getContext 0 lt not jgz { "ready" 1 setContext } } } "ready" getContext 1 eq jgz { "p6014-voice.ogg" "Also, we furnish you with one Penetrator vessel. Use it well.\nTake care of it and you will be rewarded." npcPhrase "SYREEN_WILL_GIVE_VESSEL" 1 propSet } }`
`0 freeEscortSlots gt jz { "p6014-voice.ogg" "Also, we would like to present you one of our\nPenetrator vessels. But it seems you don't have\nsufficient space for it on your flagship. Pity." npcPhrase }`

* [That's all for now, Briella. Until next time.](#exit_conversation)

# ask_refuel

`"p6014-voice.ogg" "You can refuel at our Starbase." npcPhrase`

`"ready" 0 setContext`
`0 freeEscortSlots gt jgz { "ready" 0 setContext clockGetYearOffset "SYREEN_SHIP_YEAR" propGet - "yd" setContext "yd" getContext 0 gt jgz { "ready" 1 setContext } "yd" getContext 0 eq jgz { clockGetMonth "SYREEN_SHIP_MONTH" propGet - "md" setContext "md" getContext 0 gt jgz { "ready" 1 setContext } "md" getContext 0 eq jgz { clockGetDay "SYREEN_SHIP_DAY" propGet - "dd" setContext "dd" getContext 0 lt not jgz { "ready" 1 setContext } } } "ready" getContext 1 eq jgz { "p6014-voice.ogg" "Also, Captain, we present you with one Penetrator vessel.\nWe have trust in you that you will use it well and sparingly.\nTake care of it and you will be rewarded." npcPhrase "SYREEN_WILL_GIVE_VESSEL" 1 propSet } }`
`0 freeEscortSlots gt jz { "p6014-voice.ogg" "Also, we would like to present you one of our\nPenetrator vessels. But it seems you don't have\nsufficient space for it on your flagship. Pity." npcPhrase }`

* [That's all for now, Briella. Until next time.](#exit_conversation)

# exit_conversation

`"p6014-voice.ogg" "Take care captain, please come back soon.\nThere is much more we can do for you here." npcPhrase`

`"SYREEN_WILL_GIVE_VESSEL" propGet 0 eq jz { clockGetMonth "SYREEN_SHIP_MONTH" propSet clockGetDay "d" setContext "d" getContext 28 gt "cond" setContext "cond" getContext jgz { 28 "SYREEN_SHIP_DAY" propSet } "cond" getContext jz { "d" getContext "SYREEN_SHIP_DAY" propSet } clockGetYearOffset 1 + "SYREEN_SHIP_YEAR" propSet 20 1 addEscortShips 0 "SYREEN_WILL_GIVE_VESSEL" propSet }`

`"BATTLE_SEGUE" 0 propSet`

`exit`