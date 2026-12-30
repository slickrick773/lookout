# The glossary

MENU, GLOSSARY: something to read on the board. Four parts: TERMS (the words on the screens), GEAR (the
kinds of thing Lookout names, with their drawings), MAKERS (every maker whose address alone raises a HIGH
alert, under the label the alert shows, and why it is on the list) and LORE (how this came about, by year, and
tales). Each part is one page that scrolls; there are no PREVIOUS and NEXT buttons. Nothing on it is live. The words are in `src/glossary_text.h`, the page that shows them in
Skateboard's `reader.h`, and `tests/glossary_test.cpp` checks that every entry can be read to its end on both
screens at full text size.

The voice, since 2026-12-17: someone who keeps looking over their shoulder, eyes in the sky.
The mood is in the voice. The facts are not bent for it.

Rules for an entry: our own words; what a thing is, never that something heard nearby is doing it; a date or
a claim about people or a company only with a source below. A joke may not carry a claim. A maker added to the
HIGH list in `firmware/ws_c5_35/src/watchlist_data.h` needs an entry in MAKERS.

## Where the history comes from

Read on 2026-12-17. Where the sources disagree, the entry says less, or uses the date given here.

| Entry | Source | Note |
| --- | --- | --- |
| Rats, 1903 | [Royal Institution](https://www.rigb.org/node/6238), [Hackaday](https://hackaday.com/2017/03/02/great-hacks-of-history-the-marconi-radio-hack-1903) | The day in June differs; only the year is given |
| Hopping signals, 1942 | [APS](https://www.aps.org/publications/apsnews/201106/physicshistory.cfm), [Lemelson-MIT](https://lemelson.mit.edu/resources/hedy-lamarr) | Not the first to think of it, and the entry says so |
| The Thing, 1945 | [Crypto Museum](https://cryptomuseum.com/covert/bugs/thing), [NSA](https://www.nsa.gov/portals/75/documents/news-features/declassified-documents/history-today-articles/10%202018/04OCT2018%20The%20Thing%20and%20I.pdf) | Found in 1951 or 1952: "about seven years" |
| The whistle, 1971 | [Wikipedia, John Draper](https://en.wikipedia.org/wiki/John_Draper) | 1971 is the year Esquire told the story |
| Reading plates, 1976 | [Traffic Technology Today](https://www.traffictechnologytoday.com/features/feature-who-invented-anpr-the-untold-british-story-behind-a-global-traffic-technology-revolution.html), [National Archives](https://beta.nationalarchives.gov.uk/catalogue/id/C1384872) | |
| WarGames, 1983; war driving, 2000 | [The Register, 2001](https://www.theregister.com/2001/04/13/war_driving_by_the_bay/), [Wikipedia](https://en.wikipedia.org/wiki/Wardriving) | The name is dated 1999 or 2000 |
| The open bands, 1985 | [M. Marcus](https://www.marcus-spectrum.com/page4/SSHist.html) | |
| Bluetooth's name, 1996 | [Bluetooth SIG](https://bluetooth.com/about-us/bluetooth-origin/) | Some say 1997 |
| Wi-Fi's name, 1999 | [P. Belanger, in Boing Boing](https://boingboing.net/2005/11/08/wifi-isnt-short-for.html) | |
| WEP falls, 2001 | [Wikipedia, WEP](https://en.wikipedia.org/wiki/Wired_Equivalent_Privacy) | |
| WiGLE's map, 2001 | [Wikipedia, WiGLE](https://en.wikipedia.org/wiki/WiGLE) | |
| Chalk marks, 2002 | [Wikipedia, Warchalking](https://en.wikipedia.org/wiki/Warchalking) | |
| 125 miles, 2005 | [Engadget](https://www.engadget.com/2005/07/31/unamplified-wifi-distance-record-set-at-125-miles/), [Make](https://makezine.com/article/home/defcon-new-world-record) | The team's name differs, so it is left out |
| Body cameras, 2012 | [Cambridge](https://cam.ac.uk/node/142282) | |

From general knowledge, not looked up for this page: the chip can, the fox hunt, the numbers, the 2021 and 2024
dates for tags, and that later body camera trials disagreed. Check these before they are relied on anywhere else.

## Where the makers come from

Searched on 2026-12-17 and read as search summaries, not page by page: open the source before quoting one of
these anywhere else. What a company says of itself is marked.

| Maker | Source | Note |
| --- | --- | --- |
| 70mai | [70mai](https://www.70mai.com/about) | Its own account |
| Axon | [PBS](https://www.pbs.org/newshour/economy/company-halts-plans-for-taser-drone-after-9-members-of-its-ethics-board-resign), [NBC](https://www.nbcnews.com/tech/security/axon-halts-plans-taser-drone-9-ethics-board-resign-rcna32124) | Once TASER International: the Bluetooth SIG lists both names |
| BlackVue | [BlackVue](https://blackvue.com/pages/support-cloud-lte-parking-mode) | Its own account |
| DDPAI | [DDPAI](https://ddpai.com/about/) | That its cameras make a Wi-Fi network is from the name list, not looked up |
| Decatur Electronics, 1955 | [Police1](https://www.police1.com/police-products/police-technology/radar/articles/spotlight-decatur-electronics-specializes-in-speed-enforcement-traffic-calming-products-for-le-agencies-75UoFM6DwkFMSugq) | The "first" is its own claim, and the entry says so |
| Digital Ally | [ABC15](https://www.abc15.com/national/axon-wins-patent-infringement-case-brought-by-kansas-competitor) | |
| Digital Barriers | [Intel partner page](https://intel.com/content/www/us/en/partner/showcase/storefront/a5S3b0000004tOwEAI/digital-barriers.html) | Its own account |
| DJI Osmo | none | What the block holds is in `DETECTION_COVERAGE.md` |
| EF Johnson, 1923 | [Wikipedia](https://en.wikipedia.org/wiki/EF_Johnson_Technologies), [Kenwood](https://www.kenwood.com/ca/news/2014/20140203_01.html) | |
| ELSAG | [Police1](https://www.police1.com/police-products/traffic-enforcement/license-plate-readers/press-releases/elsag-north-america-proudly-announces-its-mph-900-license-plate-recognition-system-is-now-deployed-in-all-50-states-OAkTwR1XtpWHfX9T), [Leonardo](https://www.leonardocompany-us.com/hubfs/LPR/2021%20Product%20Sheets%20for%20QR%20Codes/Mobile%20Plate%20Reader%20Product%20Sheet_qr_2021.pdf) | |
| Federal Signal, 1901 | [Federal Signal](https://www.fedsig.com/our-history/), [Wikipedia](https://en.wikipedia.org/wiki/Federal_Signal_Corporation) | |
| Flock Safety, 2017 | [Wikipedia](https://en.wikipedia.org/wiki/Flock_Safety), [Axios](https://www.axios.com/local/chicago/2025/08/26/illinois-flock-safety-cbp-license-plate-data-violations), [ABC7](https://abc7chicago.com/post/flock-safety-license-plate-camera-company-halts-cooperation-federal-agencies-among-investigation-concerns-including-il/17653876/) | The 4,000 cities are its own count |
| GoPro, Insta360 | none | General knowledge of what they make |
| Kustom Signals, 1965 | [Kustom](https://kustomsignals.com/blog/kustom-signals-celebrates-60-years-of-innovation-and-service) | Its own account |
| L3 Mobile-Vision, 1987 | [Officer.com](https://officer.com/vehicles-fleet/vehicles-equipment/in-car-video/press-release/21060006/safe-fleet-law-enforcement-safe-fleet-acquires-l3-mobile-vision) | |
| Motive | [Motive](https://gomotive.com/products/ai-dashcam/), [FreightWaves](https://ratings.freightwaves.com/?p=379909) | |
| Netradyne | [Netradyne](https://netradyne.com/fleet-safety-cameras) | Its own account |
| Nexar | [Malwarebytes](https://www.malwarebytes.com/blog/news/2025/09/nexar-dashcam-video-database-hacked), [TechCrunch](https://techcrunch.com/2017/05/09/citystream-gives-cities-real-time-road-data/) | |
| Perceptics, 2019 | [NPR](https://www.npr.org/2019/06/11/731551123/hackers-grabbed-security-camera-images-taken-at-border-crossing-cbp-says), [Wikipedia](https://en.wikipedia.org/wiki/Perceptics) | The agency did not name the contractor; reporters did |
| Pro-Vision, 2003 | [Wikipedia](https://en.wikipedia.org/wiki/Pro-Vision) | |
| Redflex | [US Justice Department, the former chief](https://www.justice.gov/usao-ndil/pr/former-redflex-ceo-sentenced-30-months-corruption-awarding-chicago-s-red-light-camera), [the official](https://www.justice.gov/usao-ndil/pr/former-city-chicago-transportation-official-sentenced-ten-years-corruption-awarding-red) | |
| Samsara | [Samsara](https://www.samsara.com/dashcam), [Merriam-Webster](https://www.merriam-webster.com/dictionary/samsara) | Why the company chose the name was not found |
| Seon Design, 1999 | [School Bus Fleet](https://www.schoolbusfleet.com/news/seon-acquired-by-safe-fleet) | |
| ShotSpotter | [Michigan Advance](https://michiganadvance.com/2025/12/15/detroit-police-officials-overseeing-gunshot-sensors-dont-know-their-locations-and-say-thats-fine/), [EPIC on WIRED's report](https://epic.org/?p=36618), [CBS](https://www.cbsnews.com/chicago/news/mayor-johnson-cancels-controversial-chicago-gunshot-detection-system/) | |
| Stalker Radar, 1989 | [Police Motor Units](https://policemotorunits.com/?p=1907) | Its own account |
| Tattile, 1988 | [Tattile](https://www.tattile.com/?p=14911), [its 2026 catalogue](https://www.tattile.com/wp-content/uploads/2026/03/tattile-enforcement-catalogue-2026.pdf) | Its own account |
| Thinkware, 1997 | [Thinkware](https://thinkwarestore.com/about-thinkware/), [Dash Cam Talk](https://dashcamtalk.com/dash-cam/thinkware-u3000-pro/) | |
| Utility, 2001 | [Police Magazine](https://www.policemag.com/technology/news/15333128/decatur-police-department-to-deploy-utilitys-bodyworn-cameras) | What starts it is its own account |
| VIEVU, 2018 | [NYPD](https://www.nyc.gov/site/nypd/news/pr1021/statement-dcpi-body-worn-camera-issue), [CBS](https://www.cbsnews.com/news/nypd-body-camera-explodes-nearly-3000-devices-recalled/) | |
| WatchGuard Video, 2019 | [Motorola's filing](https://www.sec.gov/Archives/edgar/data/68505/000006850519000025/msi09-28x19q3x10q.htm) | |
| Yuneec, 1999 | [Yuneec](https://us.yuneec.com/about-us/), [Police1](https://www.police1.com/police-products/police-drones/press-releases/yuneec-international-announces-availability-of-yuneec-h520-commercial-uav-foHgymzHUZVFdG2a/) | Its own account |
| Zepcam, 2009 | [Zepcam](https://zepcam.com/about-us/) | Its own account |
| Flock battery, in GEAR | [flock-you's notes](https://github.com/colonelpanichacks/flock-you/blob/main/datasets/firmware_derived_signatures.md) | From a Flock camera's own firmware, by that project's account |
| Flipper Zero, in GEAR | [EFF](https://www.eff.org/deeplinks/2024/03/restricting-flipper-zero-accountability-approach-security-canadian-government) | Canada later spoke of limiting it, not banning it |
