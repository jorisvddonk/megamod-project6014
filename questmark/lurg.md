# QUESTMARK-OPTIONS-HEADER

    {
      "questmark-spec": "1.0",
      "initial-state": "start",
      "initial-context": {
        "asked": "",
        "leave_reason": ""
      },
      "options": {
        "no_link_behaviour": "loopback_to_options",
        "emit_on": "end_of_line",
        "strip_leading_newlines": true
      }
    }

# start

`"BATTLE_SEGUE" 1 propSet`
`"GLOBAL_FLAGS_AND_DATA" propGet 127 gt "at_home" setContext`

`"at_home" getContext jgz { "LURG_HOME_HELLO_1.ogg" "I'm impressed you've made it this far, human-flesh.\nNow leave or be destroyed." npcPhrase }`
`"at_home" getContext jz { "LURG_SPACE_HELLO_1.ogg" "Well, human-flesh, I see you have finally wandered into this region of space. \nIt was a only a matter of time, but this intrusion into Lurg space cannot be allowed.\nFor this, you must die." npcPhrase }`

* `"at_home" getContext` I assure you, we mean you no harm. As a gesture of good will we leave the way we came. `"BATTLE_SEGUE" 0 propSet` `exit`

* `"at_home" getContext` [Okay. Is this the part where we fight now?](#goodbye_exit)

* `"at_home" getContext not` [We are on a rescue mission. A distress call was sent by one of our Allies, we must be allowed to pass.](#cant_leave) `"leave_reason" "distress" setContext`

* `"at_home" getContext not` [Prepare to suck vacuum, you hideous space slug!](#goodbye_exit)

* `"at_home" getContext not` [I assure you, we mean you no harm. As a gesture of good will we leave the way we came.](#cant_leave) `"leave_reason" "no_harm" setContext`

# goodbye_exit

`"LURG_GOODBYE.ogg" "Now it is time for you to die.\nEven if you run, you will help spread our message.\nToo long we have ignored this sector of space.\nLet it be known, the Lurg are back." npcPhrase`
`"BATTLE_SEGUE" 1 propSet`
`exit`

# cant_leave

`"leave_reason" getContext "distress" eq jgz { "LURG_DONT_INSULT_US.ogg" "Human-flesh, do not insult me. We know exactly who you are\nthe famous Vela hero who defeated the Ur-Quan Sa-Matra.\nWe know why you are here. You cannot leave alive." npcPhrase }`
`"leave_reason" getContext "distress" eq jz { "LURG_CANT_LEAVE.ogg" "You cannot be permitted to leave, human. Here you will die." npcPhrase }`

* [Please. I implore you. Let us pass peacefully. We mean no harm.](#cant_pass)

* [Ah. I see my reputation proceeds me. Well, then you know I'm not bluffing. Let us pass.](#cant_pass)

* [Before we get to the fighting, can you answer some questions for us?](#ask_questions) `"tell_us_stuff" "asked" setContext`

# cant_pass

`"LURG_CANT_PASS.ogg" "You shall not pass." npcPhrase`

* [This is your last chance for a peaceful resolution, Lurg.](#goodbye_exit)

* [Okay. Is this the part where we fight now?](#goodbye_exit)

# ask_questions

`"asked" getContext "we_kick_ass" eq "asked" getContext "we_are_powerful" eq or jgz { "LURG_EASILY_DESTROYED.ogg" "Human-flesh, you are not as powerful as you'd like to believe.\nIf we wanted you dead, we could have let the Mycon\ndestroy your world a thousand years ago.\nYou are nothing to us." npcPhrase }`
`"asked" getContext "tellus_species" eq jgz { "LURG_OUR_SPECIES.ogg" "We are the Lurg. " npcPhrase }`
`"asked" getContext "tellus_ship" eq jgz { "LURG_OUR_SHIP.ogg" "The Lurg Prawn is a lower lifeform, genetically altered\ndesigned by us to survive in the void of space." npcPhrase }`
`"asked" getContext "tellus_shielded" eq jgz { "LURG_URQUAN_ALLIANCE.ogg" "The Ur-Quan knew it would be a fatal mistake to fight against us,\nso they did wisely to ignore us." npcPhrase }`
`"asked" getContext "we_are_peaceful" eq jgz { "LURG_NOT_PEACEFUL.ogg" "Humans, peaceful? Is that what you really think?\nWhen the rest of humanity was locked inside a slave shield\nand had but the meager resources of your Earth\nyour species practically killed each other fighting over the scraps.\nYou would have died within two generations\nhad you not been emancipated by the Chmmr." npcPhrase }`
`"asked" getContext "tellus_species" eq "asked" getContext "tellus_ship" eq or "asked" getContext "tellus_shielded" eq or "asked" getContext "we_are_peaceful" eq or "asked" getContext "we_kick_ass" eq or "asked" getContext "we_are_powerful" eq or not jgz { "LURG_ASK_YOUR_QUESTIONS.ogg" "Always the curious ape. Ask your questions." npcPhrase }`

`"lurg_tellus_species_disabled" propGet 0 eq "lurg_tellus_ship_disabled" propGet 0 eq or "lurg_tellus_shielded_disabled" propGet 0 eq or "lurg_we_are_peaceful_disabled" propGet 0 eq or "lurg_you_look_familiar_disabled" propGet 0 eq or jz { "cant_pass" goto }`

* `"lurg_tellus_species_disabled" propGet 0 eq` [What can you tell us about your species?](#ask_questions) `"lurg_tellus_species_disabled" 1 propSet` `"tellus_species" "asked" setContext`

* `"lurg_tellus_ship_disabled" propGet 0 eq` [What can you tell us about your ship?](#ask_questions) `"lurg_tellus_ship_disabled" 1 propSet` `"tellus_ship" "asked" setContext`

* `"lurg_tellus_shielded_disabled" propGet 0 eq` [Why weren't you slave shielded by the Ur-Quan?](#ask_questions) `"lurg_tellus_shielded_disabled" 1 propSet` `"tellus_shielded" "asked" setContext`

* `"lurg_we_are_peaceful_disabled" propGet 0 eq` [If you know us, don't you know we only want peace?](#ask_questions) `"lurg_we_are_peaceful_disabled" 1 propSet` `"we_are_peaceful" "asked" setContext`

* `"lurg_you_look_familiar_disabled" propGet 0 eq` [You look strangely familiar. You have a face I don't think I'd forget.](#you_feel_us) `"lurg_you_look_familiar_disabled" 1 propSet` `"you_look_familiar" "asked" setContext`

* `"lurg_tellus_species_disabled" propGet 0 eq "lurg_tellus_ship_disabled" propGet 0 eq or "lurg_tellus_shielded_disabled" propGet 0 eq or "lurg_we_are_peaceful_disabled" propGet 0 eq or "lurg_you_look_familiar_disabled" propGet 0 eq or` [I think I'm done with the questions.](#cant_pass)

# you_feel_us

`"LURG_YOU_FEEL_US.ogg" "You can feel it in the back of your mind, can't you\nsomehow, you've always felt we were watching you.\nWe know more about you than you can possibly imagine\nhero of Sa-Matra." npcPhrase`

* [Oh. Great. I'm so famous, I got alien stalkers now or something?!](#we_know_all)

* [Oh. That's not creepy at all.](#we_know_all)

* [I don't know, I can imagine quite a lot.](#we_know_all)

# we_know_all

`"LURG_WE_KNOW_ALL.ogg" "We make it our business to know. Knowledge is power. That is all you need to know." npcPhrase`

* [Look. We kicked the Ur-Quan's butt; well, butt equivalent. Why should we be scared of you?](#ask_questions) `"we_kick_ass" "asked" setContext`

* [I warn you. We can be a powerful enemy. Surely there is a peaceful way out of this.](#ask_questions) `"we_are_powerful" "asked" setContext`