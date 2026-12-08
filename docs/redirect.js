// Send old Lume URLs (/ko/mod/json/tutorial/modding/) to mdBook pages (/mod/json/tutorial/modding.html).
const old = location.pathname.match(/^(?:\/(?:en|ko|ja|ru|de)(?=\/|$))?(\/.*?)\/?$/)
if (document.title.startsWith("Page not found") && old && !old[1].endsWith(".html")) {
  location.replace(`${old[1] === "/" ? "/" : `${old[1]}.html`}${location.hash}`)
}
