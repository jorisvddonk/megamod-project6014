# QUESTMARK-OPTIONS-HEADER

    {
      "questmark-spec": "1.0",
      "initial-state": "start",
      "initial-context": {
        "shofixti_hist": 0
      },
      "options": {
        "no_link_behaviour": "loopback_to_options",
        "emit_on": "end_of_line",
        "strip_leading_newlines": true
      }
    }

# start

`"SHOFIXTI_COLONY_MET" propGet 0 eq jgz { "blackscreen_intro" goto }`
`"SHOFIXTI_COLONY_MET" propGet 0 eq jz { "returning_intro" goto }`

# blackscreen_intro

`"p6014-voice.ogg" "$... . .#. .../<CH_...$" npcPhrase`

* [Eh... hello?](#blackscreen1)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# blackscreen1

`"p6014-voice.ogg" "$*Message from communication application: Incoming signal highly degraded.*$\n$*Proceed with error tolerant reconstruction protocol?*$" npcPhrase`

* [Yes, yes, go ahead.](#blackscreen2)
* [Reason for the degradation?](#blackscreen_degraded)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# blackscreen_degraded

`"p6014-voice.ogg" "$*Query submitted to analytical application, please wait.*$\n$*Query returned \_0.001 ms runtime\_ with following result.*$\n$*Severe weather event has dropped most communication grid.*$\n$*All signals are routed through a single class-3 communication satellite.*$" npcPhrase`

* [Very well, proceed.](#blackscreen2)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# blackscreen2

`"p6014-voice.ogg" "... airlock... , ... casualties ... . ... out." npcPhrase`

* [Sounds nasty down there.](#blackscreen3)
* [What is going on?](#blackscreen3)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# blackscreen3

`"p6014-voice.ogg" "$*Message from communication application: sufficient bandwidth now available...*$ \n$*...for standard communication, please stand by.*$" npcPhrase`

`"proper_intro" goto`

# proper_intro

`"SHOFIXTI_COLONY_MET" propGet 0 eq jgz { "SHOFIXTI_COLONY_MET" 1 propSet "p6014-voice.ogg" "Greetings, Captain." npcPhrase }`

* [Hey, you are a female.](#proper_intro_woman)
* [Hey baby. You're kind of cute for a space dog.](#proper_intro_creep)
* [Well met, Madam. With whom do I have the pleasure?](#hiroku_intro)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# proper_intro_woman

`"p6014-voice.ogg" "Astute observation, Captain. I would suggest that you withhold yourself from\nsharing similar truisms in future dealings with members of alien races. \nMy understanding is that the reproductive capacities of oneself\nare generally considered a delicate subject." npcPhrase`

* [Well, that's nice. Now can you please be a dear and connect me to whomever is in charge?](#hiroku_intro)
* [Sorry! You Shofixti can't take a joke! ](#just_joking_reply)
* [I don't know what got into me. I apologize.](#sorry_disrespectful_reply)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# proper_intro_creep

`"p6014-voice.ogg" "Captain, with a due respect\nBy your standards, I may be young, and I may be small\nbut if you try to harass me again,\nI shall kick your butt so hard it will make a Glory Device look like a firecracker." npcPhrase`

* [Sorry! You Shofixti can't take a joke! ](#just_joking_reply)
* [I don't know what got into me. I apologize.](#sorry_disrespectful_reply)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# just_joking_reply

`"SHOFIXTI_COLONY_INTRODUCED" 1 propSet`
`"p6014-voice.ogg" "Or perhaps your jokes need to be better.\nJust in case you wanted to know...\nI am Administrator Hiroku. I am in charge of this colony." npcPhrase`

`"main_loop" goto`

# sorry_disrespectful_reply

`"p6014-voice.ogg" "Well since you did... save our civilization from extinction\nApology accepted. Allow me to introduce myself." npcPhrase`

`"hiroku_intro" goto`

# hiroku_intro

`"SHOFIXTI_COLONY_INTRODUCED" 1 propSet`
`"p6014-voice.ogg" "Captain, I am Administrator Hiroku. I am in charge of this colony.\nI am sure you have many questions. I have a few moments in my schedule\nto bring you up to date on pertinent matters." npcPhrase`

`"main_loop" goto`

# returning_intro

`"p6014-voice.ogg" "Welcome back, Captain." npcPhrase`

`"SHOFIXTI_COLONY_INTRODUCED" propGet 0 eq jgz { "proper_intro" goto }`
`"SHOFIXTI_COLONY_INTRODUCED" propGet 0 eq jz { "main_loop" goto }`

# main_loop

`"SHOFIXTI_COLONY_INTRODUCED" 0 eq jgz { "SHOFIXTI_COLONY_INTRODUCED" 1 propSet }`

* `@once` [What is going on down there? Do you require assistance?](#news)

* `"shofixti_culture_disabled" propGet 0 eq` [I am deeply fascinated by your culture. Can you shed light on some specifics?](#culture_intro)

* `@once` [Is there any information you can give me about the lost patrol's distress call.](#distress)

* [Ohh... look at the time! I really must be going.](#exit_conversation)

# news

`"SHOFIXTICOL_CURRENT_NEWS_STACK" propGet 0 eq jgz { "SHOFIXTICOL_CURRENT_NEWS_STACK" 1 propSet "p6014-voice.ogg" "As you must be aware, we are experiencing a severe weather event. \nSeveral of the new habitats were destroyed\nour ongoing search and rescue effort approximate 20 casualties and 100 injured.\nI kindly acknowledge your help offer but there is nothing more that can be done now." npcPhrase }`
`"SHOFIXTICOL_CURRENT_NEWS_STACK" propGet 0 eq jz { "p6014-voice.ogg" "We have managed to clear up most of the debris left by the storm\nand repairs are underway, as you can see.\nI thank you for your concern, but we will cope by ourselves." npcPhrase }`

`"main_loop" goto`

# distress

`"p6014-voice.ogg" "The long-range survey patrols are the best hope for us to survive as a species\nand their existence is solely due to the non-fanatic faction of our government.\nAlas, since I have been tasked with leading this colony\nI have no further information about their success. \nI suggest contacting our scout fleet in the nearby area. \nYou can find them easily enough in the nearby systems." npcPhrase`

`"main_loop" goto`

# culture_intro

`1 "shofixti_hist" setContext`
`"p6014-voice.ogg" "I would be glad to, Captain. What do you want to know?" npcPhrase`

`"culture_menu" goto`

# culture_menu

* `@once` [To be honest, I am a bit surprised to see a female in such a critical position in Shofixti society.](#culture_surprised)

* `@once` [So, I've heard the Shofixti society is pretty... gender-inequal, right?](#culture_gender)

* `"shofixti_hist" getContext 1 eq` [How have you managed to organize here on such a short timescale? And how were you selected for this post?](#culture_hist1)

* `"shofixti_hist" getContext 2 eq "shofixti_hist2_disabled" propGet 0 eq and` [Sounds like you got things covered, your race in such capable hands will strengthen the Alliance.](#culture_hist2)

* `"shofixti_hist" getContext 2 eq "shofixti_hist2_disabled" propGet 0 eq and` [2.3%? Guess Shofixti resurrection is one task I can wipe of my todo list.](#culture_hist2)

* `"shofixti_hist" getContext 3 eq` [Why did you settle here? I saw plenty of habitable planets during the war, even, hmm... depopulated some of them.](#culture_hist3)

* `"shofixti_hist" getContext 4 eq` [Third grandmother? Are you talking about the maidens I have rescued from Zex's vaults?](#culture_hist4)

* [That's enough on your culture for now, thanks.](#leave_culture)

* [Ohh... look at the time! I really must be going.](#exit_conversation)

# culture_surprised

`"p6014-voice.ogg" "It saddens me but your surprise is an appropriate response. You see, Shofixti culture\nhas never had the chance for female suffrage to occur before it was tossed into the war.\nAs you are very well aware, we have returned from the brink of extinction. We cannot afford\nto keep half the workforce tending to homekeeping and similar such trivialities.\nWe must utilize each person's potential  to survive. We need scientists, engineers, technicians\nso everyone receives the best education possible tailored to his or hers capabilities." npcPhrase`

`"culture_menu" goto`

# culture_gender

`"p6014-voice.ogg" "Well, now that you mention it\nthe Shofixti males still prefer flying around looking for fights\nand when they find one\nthey just end up just blowing themselves up.\nOne could wonder if that is the best way settle a fight.\nMeanwhile the women stay home, and run everything.\nEducation, manufacturing, food, all done by females.\nShofixti men are loving, noble creatures, fearsome fighters\nbut they are also stupid. " npcPhrase`

* [I didn't think about it that way. I understand your burden.](#culture_gender_sad)
* [Humans are different. You should follow our example.](#culture_gender_diff)
* [That's enough on your culture for now, thanks.](#leave_culture)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# culture_gender_sad

`"p6014-voice.ogg" "You do? A truly enlightened male! I'm sure your mate is with you now." npcPhrase`

* [Actually.... she's back home on Unzervault. Taking care of our things there.](#culture_gender_gf)
* [That's enough on your culture for now, thanks.](#leave_culture)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# culture_gender_diff

`"p6014-voice.ogg" "Oh, really? Tell me, where is your mate?" npcPhrase`

* [Actually.... she's back home on Unzervault. Taking care of our things there.](#culture_gender_gf)
* [That's enough on your culture for now, thanks.](#leave_culture)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# culture_gender_gf

`"p6014-voice.ogg" "...I see." npcPhrase`

* [That's enough on your culture for now, thanks.](#leave_culture)
* [Ohh... look at the time! I really must be going.](#exit_conversation)

# culture_hist1

`"p6014-voice.ogg" "As for organization\nwe are constantly reducing our reliance on Alliance aid, and per the severe circumstances\nwe are within potential success ranges in all simulations.\nCaptain, I beg you to forgive my lack of humility, but I am one of a selected few Shofixti\nthat were brought up on Chmmr prime. The Chmmr found 157 pivotal roles that, if efficiently\nmaintained, may increase the chances of our reaching goal of sufficient population variance\nup to 2.3%. One of these roles, obviously, is the colony administrator.\nI am educated in disaster scenario management, resource planning, sociology, and political science.\nIn your earthling terminology, I acquired 4 PhDs within the last 4 years." npcPhrase`

`"shofixti_hist" getContext 1 + "shofixti_hist" setContext`

`"culture_menu" goto`

# culture_hist2

`"p6014-voice.ogg" "Captain, regardless of your opinion of my situation, we are fighting for our lives daily.\nBeta Gorno I is hardly suitable for Shofixtikind to rekindle its flame." npcPhrase`

`"shofixti_hist2_disabled" 1 propSet`
`"shofixti_hist" getContext 1 + "shofixti_hist" setContext`

`"culture_menu" goto`

# culture_hist3

`"p6014-voice.ogg" "Captain, in order for you to understand this ridiculous choice, you must understand that\nthe current Shofixti population has become very religious.\nWe were quite a superstitious race before the war, but now it affects decision making.\nWe can thank this lapse of judgement mainly to the dominance\nof Kishi-Bojin, my mother, third grandmother." npcPhrase`

`"shofixti_hist" getContext 1 + "shofixti_hist" setContext`

`"culture_menu" goto`

# culture_hist4

`"p6014-voice.ogg" "In spite all evidence, it seems you have not yet figured out Shofixti physiology.\nHow old am I, Captain? Or rather how old can I possibly be? \nI'll answer that for you. I am seven years old.\nCaptain, we are already raising our third generation. \nUnder different circumstances we could replenish our\npopulation with 10 years, probably returning to our\nsenseless feuds and local wars to keep our population in check.\nWith the number of Kishi-Bojin's supporters in a sharp rise\nwe might see one of those wars pretty soon." npcPhrase`

`"shofixti_hist" getContext 1 + "shofixti_hist" setContext`

`"culture_menu" goto`

# leave_culture

`"p6014-voice.ogg" "Very well." npcPhrase`

`"shofixti_culture_disabled" 1 propSet`

`"main_loop" goto`

# exit_conversation

`"SHOFIXTI_COLONY_MET" propGet 1 gt jgz { "p6014-voice.ogg" "Goodbye, Captain." npcPhrase }`
`"SHOFIXTI_COLONY_MET" propGet 1 gt jz { "p6014-voice.ogg" "$... ...$" npcPhrase }`

`"BATTLE_SEGUE" 0 propSet`

`exit`
