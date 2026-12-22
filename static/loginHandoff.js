// The engine stores name + password so the player is logged in on the next start. The server only
// has a hash and the password must not be in the URL, so the page where it was entered hands it to
// the map page inside this browser tab.
const LOGIN_KEY = "cloudbaseLogin";

function rememberLogin(name, pw) {
    const value = JSON.stringify({ key: LOGIN_KEY, name: name, pw: pw });
    try {
        sessionStorage.setItem(LOGIN_KEY, value);
    } catch (e) {
        window.name = value; // storage can be blocked, e.g. in the Unreal browser; survives navigation too
    }
}

// Password entered in this tab for that user, or null (e.g. when a token link was opened directly)
function recallPassword(name) {
    let value = null;
    try {
        value = sessionStorage.getItem(LOGIN_KEY);
    } catch (e) { }
    try {
        const login = JSON.parse(value || window.name);
        return login.key === LOGIN_KEY && login.name === name ? login.pw : null;
    } catch (e) {
        return null;
    }
}

// Call before the ue4 helper is set up: that one creates a dummy "ue" object in normal browsers
function runsInUnreal() {
    return (typeof ue === "object" && ue !== null && typeof ue.interface === "object")
        || /UnrealEngine/i.test(navigator.userAgent);
}
