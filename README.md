<div id="toc">
  <ul style="list-style: none">
    <summary>
      <h1> foobor </h1>
		<img src="./img/logo_light_2k.png" alt="Foobor logo" title="Foobor" align="right" height="200" />
    </summary>
  </ul>
</div>


A foobar2000-like music player for Linux. 

<div align="center">
<img alt="" title="Nothing is playing" src="./img/dormant.png" width="97%"/>
<img alt="" title="Parkway Drive" src="./img/parkway-drive.png" width="97%"/>
<img alt="" title="Periphery" src="./img/periphery.png" width="97%"/>
</div>

![til](./img/akudama.gif)

## Features

- Left/Right channel semi-customisable spectrum
- Album artist list
- Album art buttons
- Lyric panel for synced or unsynced
- Playlist view with resizeable, customisable columns for custom tags
- Settings and layout save between sessions
- Album grouping (instrumental, deluxe, etc...)
- Global and local shortcuts
- Animated background which changes based on playback state

<div align="center">
  <table>
    <tr>
      <td align="center"><img src="./img/resumed.png" width="100%"/><br/><em>While Playing</em></td>
      <td align="center"><img src="./img/paused.png" width="100%"/><br/><em>When Paused</em></td>
    </tr>
  </table>
</div>

## Roadmap (mostly in priority order)

### Fixes
* [x] Lyrics
* [x] Album art colour picker sometimes makes strange choices
* [x] Playlist playing order
* [x] Refresh library
* [x] Scroll bar on album artist view (only loads correctly when playing a track for the first time)
* [x] Centred text on album view grid
* [x] Redesign settings
* [x] Volume is too loud
* [x] Album art load times
- [ ] Shortcuts
	* [x] Global
	* [x] Make new ones
	* [x] Delete entries
	- [ ] Select change in volume
- [ ] Playlist
	* [x] Draggable selection
	* [x] Remove songs
	* [x] Selection is effectively as tracks play in playlist, selection should stay still
	* [x] View tags
	* [x] Change tags
	- [ ] Custom grouping
	* [x] Right-click -> copy (path, name, artist, album artist)
	* [x] Need a now playing icon for the columms
		* [x] Fix volume change on column update
	* [ ] When clicking on an album to see it while currently in a playlist, make a copy of current playlist, allow restoration of that playlist
* [ ] Browser
	* [x] Make single-clicking an album replacing a playlist a toggle-able setting
	- [ ] Browser is weird (views other than albumartist don't always work)
	* [x] Before album art is loaded, the selection is displayed with a white border, keep that border once albums are loaded and use it to represent select in album browser
	* [x] Currently, the settings to have a default verison of an album is for all types (Remastered, Deuluxe) - shoud make it so that there can be rules (if Remastered, that is default, if deluxe, original verison is default)
	- [ ] Browser scrolls to fast
	- [ ] Outlines should be not just white since sometimes that is hard to see
	- [ ] Add right-click menu that allows playing and queuing
* [x] Progress curently reads: current-time/total-track-time (total-playlist-time) but should be current-time/total-track-time (current-time-in-playlist/total-playlist-time)
- [ ] Progress bar make smoother with short tracks.
- [ ] Spectrum and colours should not just pause when toggled off, they should disappear.
- [ ] Refresh album art from new tag? Full re-scan doesn't seem to do it.
* [x] Start of application should bring up the previously closed music. 
- [ ] Also, the "no music queued" state looks different in its UI to normal playing state. Fix.


### Short-Term
- [ ] Support for albumtitle and title - for example when the album is "Live at the Royal Albert Hall" every track does not need (Live at the Royal Albert Hall) appended
- [ ] Make text in brackets grey
- [ ] Change album sort order incoming tracks
- [ ] Add ability to tag with a abbrivated album name
- [ ] Ability to (re)scan specific folders
* [ ] replaygain
	* [x] Reading
	* [ ] Scanning
	* [ ] Tagging
	* [x] Spectrum should also have replaygain to keep even
* [x] Spectrum and background animation toggle
* [ ] Optional delay to audio for spectrum syncing? (Would present itself in settings as "spectrum lead: 10ms")
- [ ] Settings should be accessible from representative panels (like playlist)
- [ ] Albums context menu where user can select (Studio Albums, EPs, Singles, Demos)
- [ ] last.fm integration
- [ ] Configurable output device
- [ ] Playlist support (removing album grouping?)
- [ ] Wiki links for artists or bands?
- [ ] Click on lyrics to seek
- [ ] Proper multi-artist, multi-genre, etc... support for database
- [ ] As well as album-artist drop down, add genre
	- [ ] two-column layout with genre and style
- [ ] Playlist sortable columns
* [x] Database BANDMEMBERS support
* [ ] Clickable links from the "albumartistinfo" pane

### Long-Term
- [ ] Be able to view and change tags in-app
- [ ] Support playlists, composers, artists, genres, etc.. where album artists currently is
- [ ] More customisable UI (like foobar2000)
- [ ] Lyric lookup using online services
- [ ] Look at easier installation on other operating systems
- [ ] More than one album art supported (can change to look at front, back, disc, etc...)
- [ ] Disc spinnging animation for disc art (will be a setting)
- [ ] Support custom shortcuts (locally and globally) for commands, as well as tag updates


## Acknowledgements

- Thank you, [colorthief-cpp](https://github.com/akash1474/fast-colorthief-cpp) for enabling the colour-changing UI from album art. I did not use the API for this due to my intent to keep this application working fully even if offline.
- Thank you to xxidbr9 for [the Balatro animation code.](https://www.shadertoy.com/view/XXtBRr) Without it, the animated background would not be possible.
- Thank you, Iz Foo, for the logo.
- I did use **LLM**s to help with this project, as it's my first in **C++**, including **Claude**, **ChatGPT**, and **DeepSeek**.
