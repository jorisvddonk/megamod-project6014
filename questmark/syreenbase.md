# QUESTMARK-OPTIONS-HEADER

    {
      "questmark-spec": "1.0",
      "initial-state": "start",
      "initial-context": {
        "syreenbase_not_hot_disabled": 0,
        "syreenbase_huge_fan_disabled": 0
      },
      "options": {
        "no_link_behaviour": "loopback_to_options",
        "emit_on": "end_of_line",
        "strip_leading_newlines": true
      }
    }

# start

`"BATTLE_SEGUE" 0 propSet`
`"SYREEN_MET" propGet 0 eq jgz { "SYREEN_MET" 1 propSet }`

`"p6014-voice.ogg" "Sorry handsome, but your princess is in another castle." npcPhrase`

* [Yeah, my girlfriend used to work here and I was just... Holy Crap! I mean, uhh... Greetings. ](#after_holy_crap)
* [Hi there! I'm just visiting. My girlfriend used to work here.](#after_hello)
* [Am I lost? This is the Syreen homeworld, right?](#after_am_i_lost)
* [Talana asked I stop by to say "hi".](#nice_complement)

# after_holy_crap

`"p6014-voice.ogg" "Sugar, she was right about you. You are a cutie." npcPhrase`

`"ask_menu" goto`

# after_hello

`"p6014-voice.ogg" "Welcome back to our home Captain! We all know about you here.\nI'm just filling in since Talana left.\nI suggest talking to our Syreen Commander on the planet below." npcPhrase`

`"ask_menu" goto`

# after_am_i_lost

`"p6014-voice.ogg" "Sure is! I suggest you talk to the Syreen Commander\non the planet below for any questions. " npcPhrase`

`"ask_menu" goto`

# nice_complement

`"p6014-voice.ogg" "Awww. Isn't she just a sweetheart? You tell her Lucielle says \"Hi\"." npcPhrase`

* [Alright, Lucielle. I'll tell her.](#after_i_ll_tell_her)
* [What a lovely name.](#after_perfect_name)
* [I've got some minerals to drop off.](#sell_minerals)
* [Well, ummm, I really must be going now.](#exit_conversation)

# after_i_ll_tell_her

`"p6014-voice.ogg" "Sugar, she was right about you. You are a cutie." npcPhrase`

`"ask_menu" goto`

# after_perfect_name

`"p6014-voice.ogg" "Why, thank you, sugar!" npcPhrase`

`"ask_menu" goto`

# ask_menu

* `"syreenbase_huge_fan_disabled" propGet 0 eq` [BIG fan of the Syreen. Err... No, huge Fan. I mean, Syreen are awesome.](#after_huge_fan) `"syreenbase_huge_fan_disabled" 1 propSet`
* `"syreenbase_not_hot_disabled" propGet 0 eq` [I thought all Syreen were supposed to be hot! No offense.](#after_not_hot) `"syreenbase_not_hot_disabled" 1 propSet`
* `sisTotalElementMass 0 gt` [I've got some minerals to drop off.](#sell_minerals)
* [Well, ummm, I really must be going now.](#exit_conversation)

# after_not_hot

`"p6014-voice.ogg" "None taken. Not everybody can handle this much woman\nyour loss Captain. Most Syreen are skinny." npcPhrase`

`"ask_menu" goto`

# after_huge_fan

`"p6014-voice.ogg" "Well, the Syreen are big fans of you Captain. \nFrankly, the story of the handsome captain\nwho freed us from the Ur-Quan made many Syreen jealous of Talana." npcPhrase`

`"ask_menu" goto`

# sell_minerals

`"p6014-voice.ogg" "We don't have many transport ships, so the minerals help. Thanks!" npcPhrase`
`syreenSellMinerals pop`

`"ask_menu" goto`

# exit_conversation

`"p6014-voice.ogg" "Come back anytime, sugar!" npcPhrase`

`"BATTLE_SEGUE" 0 propSet`
`exit`