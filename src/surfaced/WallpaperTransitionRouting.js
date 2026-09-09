.pragma library

// Output objects are compared by identity: a replacement with the same name
// cannot inherit an in-flight surface. A new token always gets an empty turn
// so the previous surface is unloaded before another image pair is prepared.
function next(routedToken, targetScreen, requestToken, matchingScreens, motionEnabled) {
    if (!requestToken)
        return { action: "clear" };
    if (routedToken !== requestToken)
        return { action: "replace", token: requestToken };
    if (!motionEnabled && !targetScreen)
        return { action: "fail", reason: "motion" };
    if (matchingScreens.length !== 1 || (targetScreen && targetScreen !== matchingScreens[0]))
        return { action: "fail", reason: "output" };
    if (!targetScreen)
        return { action: "prepare", screen: matchingScreens[0] };
    return { action: "keep" };
}
