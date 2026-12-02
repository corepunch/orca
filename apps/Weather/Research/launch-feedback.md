# Weather launch feedback

Reviewed December 2026. Individual reviews and threads identify workflows and
failure cases. Their votes and ratings do not measure demand across an audience.
The [implementation plan](../PLAN.md) tracks existing features and integrations.

| App | Signal from users | In this PR | Next candidate |
| --- | --- | --- | --- |
| Weather | Users prize usable layers and want to see conditions that matter together. [Windy.com App Store reviews](https://apps.apple.com/us/app/windy-com/id1161387262?see-all=reviews) | Show feels-like temperature, rain probability and gusts in outdoor planning. | Let users pin the conditions they check first on the place hub. |
| Surfers’ | Surfers describe checking a simple summary first, then reaching for a second app for detail. [r/surfing alternatives thread](https://www.reddit.com/r/surfing/comments/1bd5q4q/surfline_alternatives/) | Put swell direction beside size and period with shore-relative wind and tide where available. | Make the break’s local buoy and beach-condition links tappable, with coverage visible up front. |
| Fishers’ | Fishbrain reviewers say useful features are hard to reach without paying. Android reviews also describe problems trusting suggested spots. [App Store](https://apps.apple.com/us/app/fishbrain-fishing-app/id477967747?platform=iphone&see-all=reviews) · [Android reviews](https://www.appbrain.com/app/fishbrain-local-fishing-map-and-forecast-app/com.fishbrain.app) | Keep planning on the saved water freely available. Add gusts alongside pressure trend, rain probability and tide where available. | Let anglers choose their own supported river gauge and see its distance and observation age. |
| Sailors’ | A Windy.app reviewer uses wind direction against tide and reports serious tide discrepancies in two Scottish firths. Other reviewers value side-by-side models. [UK App Store](https://apps.apple.com/gb/app/windy-app-wind-tides-radar/id997079492?platform=iphone&see-all=reviews) · [US App Store](https://apps.apple.com/us/app/windy-app-wind-tides-radar/id997079492?see-all=reviews) | Show the spread of modeled wind speeds with hourly wind, gusts and direction. | Add direct links to official local tide stations and flag the coverage of modeled streams. |
| Hikers’ | Hikers compare hourly forecasts at the summit’s actual elevation and question whether valley forecasts describe the route. [r/wmnf](https://www.reddit.com/r/wmnf/comments/1jzymea) · [r/hiking](https://www.reddit.com/r/hiking/comments/1wjxp4m/weather_appswebsites/) | Label summit conditions when available and show summit gusts and precipitation probability. Display a dash for unknown gusts. | Let users compare summit and trailhead by hour for their own saved route. |
| Gardeners’ | Sprinkler users report watering after several rainy days and ask why automatic decisions were made. [Rachio community](https://community.rachio.com/t/its-rained-for-3-days-and-rachio-still-watered/22121) | Show wind and gusts beside soil temperature and rain probability when planning garden work. The existing water-balance card covers watering separately. | Let users enter a local rain-gauge reading and show its contribution to the water balance. |
| Stargazers’ | Clear Outside reviewers describe difficulty reading its colors and checking forecast reliability. Stargazers discuss cross-checking forecasts. [Google Play](https://play.google.com/store/apps/details?id=com.flo.clearoutside) · [r/AskAstrophotography](https://www.reddit.com/r/AskAstrophotography/comments/15r0htk/best_stargazing_forecast_appwebsite/) | Label low, mid and high cloud cover alongside darkness and the Moon. Name both dates when a good window crosses midnight. | Compare cloud layers from separate models for the same night at the same place. |

Every edition gets an explained hourly forecast and a card on its activity
page for the best eligible good window in the next 24 forecast hours.
The window uses activity-specific thresholds and skips gaps and poor or fair
hours. A forecast without a qualifying hour says so. The existing edition
cards keep their priority for warnings, tides, frost and other short answers.

## Free beta and recruitment

Keep all editions free at launch, with forecasts and planning available
without a subscription or account. Start with an iOS TestFlight beta for
Stargazers’ Weather and Fishers’ Weather. Their screenshots can demonstrate
two distinct decisions: picking a dark, clear hour or choosing when to head
to a saved water. Use a public TestFlight link after beta review. Release each
validated edition as a free App Store listing. Evaluate Google Play after the
same edition workflows have passed on Android. [Apple TestFlight](https://developer.apple.com/testflight/)

Recruit a small cohort per hobby using subreddit feedback threads or posts
where moderator rules allow it. Start by checking r/AskAstrophotography and
r/FishingForBeginners for an appropriate thread. Disclose that we built the app, show one
real screenshot, and ask testers for the place, hour, expected conditions,
and what they observed. For fishing, a general area is sufficient. Track
TestFlight installs, reports with reproducible details, and how many testers
say they used it again to plan an outing. Decide whether to advertise after
the second-week feedback comes in. [Reddit community guidance](https://support.reddithelp.com/hc/en-us/articles/28012014962580-How-do-I-keep-spam-out-of-my-community)

Before sharing the public link, confirm application distribution terms,
attribution and expected traffic with the forecast providers. Open-Meteo’s
free hosted API has a non-commercial use restriction and request limits.
App Store price and provider terms are separate decisions. [Open-Meteo terms](https://open-meteo.com/en/terms)
