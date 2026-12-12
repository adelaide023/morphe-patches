# Patches

> Generated from `patches-list.json` for **v1.4.2** (`main`)&nbsp;&nbsp;&middot;&nbsp;&nbsp;**12 patches** across **1 apps**&nbsp;&nbsp;&middot;&nbsp;&nbsp;back to [README](README.md)

---

## Candy Crush Saga (com.king.candycrushsaga)

<img src="https://publicmetadata.co.uk/com.king.candycrushsaga" width="48" height="48" align="top" alt="">

**Supported versions:**

| 1.340.0.1 | 1.341.2.1 | 1.342.2.4 |
| :---: | :---: | :---: |

| Patch | Details |
|---|---|
| <a id="candy-crush-saga-add-boosters"></a>[**Add boosters**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/misc/boosters/AddBoostersPatch.kt) | Adds 1,000 of each booster every time the game starts. A booster is usable from its usual level, or from the first level with Unlock booster slots. |
| <a id="candy-crush-saga-add-extra-moves"></a>[**Add extra moves**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/misc/moves/AddExtraMovesPatch.kt) | DIAGNOSTIC — log-only test build, no behaviour change. 105 extra moves with a +105 popup; unlocks all levels locally. Logs every unlock + booster check to Downloads/hxCandyCrush.log on the phone — play, tap a far-ahead level, launch boosters, then share the log file from the Downloads folder. |
| <a id="candy-crush-saga-disable-events"></a>[**Disable events**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/misc/events/DisableEventsPatch.kt) | Turns off limited-time events such as races, quests and leagues. |
| <a id="candy-crush-saga-disable-notifications"></a>[**Disable notifications**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/misc/notifications/DisableNotificationsPatch.kt) | Stops game reminders and the notification permission prompt. |
| <a id="candy-crush-saga-disable-tracking"></a>[**Disable tracking**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/misc/tracking/DisableTrackingPatch.kt) | Stops AppsFlyer, Braze, Firebase Analytics and Google measurement from collecting data, and removes the advertising ID and install referrer permissions. Braze push and in-app messages stop too. |
| <a id="candy-crush-saga-hide-ads"></a>[**Hide ads**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/ads/HideAdsPatch.kt) | Stops ad networks from starting and blocks rewarded and interstitial ads. |
| <a id="candy-crush-saga-parked-app-for-android-auto"></a>[**Parked app for Android Auto**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/misc/androidauto/ParkedAppPatch.kt) | Lists the game on the Android Auto car screen while parked. Requires Android 15 or newer. Android Auto needs Unknown sources turned on in its developer settings. |
| <a id="candy-crush-saga-remove-ad-offers"></a>[**Remove ad offers**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/ads/offers/RemoveAdOffersPatch.kt) | Removes offers to watch an ad for extra moves, lives or boosters. |
| <a id="candy-crush-saga-remove-offer-pop-ups"></a>[**Remove offer pop-ups**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/layout/popups/RemoveOfferPopupsPatch.kt) | Removes pop-ups selling bundles, passes and limited-time offers. |
| <a id="candy-crush-saga-remove-rating-prompts"></a>[**Remove rating prompts**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/misc/rating/RemoveRatingPromptsPatch.kt) | Removes prompts asking to rate the game after a level. |
| <a id="candy-crush-saga-unlimited-lives"></a>[**Unlimited lives**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/misc/lives/UnlimitedLivesPatch.kt) | Adds 24 hours of unlimited lives every time the game starts. |
| <a id="candy-crush-saga-unlock-booster-slots"></a>[**Unlock booster slots**](patches/src/main/kotlin/app/morphe/patches/candycrushsaga/misc/slots/UnlockBoosterSlotsPatch.kt) | Unlocks all booster slots from the first level. |

---
