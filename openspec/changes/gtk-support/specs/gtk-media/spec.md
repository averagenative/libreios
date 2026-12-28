# gtk-media

## ADDED Requirements

### Requirement: Playback

GTK's media widgets SHALL play the video and sound formats that iOS plays.

#### Scenario: Video

- **WHEN** a program shows an H.264 video in a video widget and the person taps play
- **THEN** picture and sound play together, and the person can pause and seek

#### Scenario: Unknown format

- **WHEN** iOS cannot play the file
- **THEN** the program gets an error and the app goes on

### Requirement: Good behaviour with other sound

Sound SHALL stop for a phone call. Other apps' sound SHALL go on until the app plays its own.

#### Scenario: Music of another app

- **WHEN** music plays and the person opens an app that is silent
- **THEN** the music goes on

### Requirement: Recording by permission

The app SHALL record sound only after the person allowed it, and SHALL ask at the first recording.

#### Scenario: Refused

- **WHEN** the person refuses the microphone
- **THEN** the program gets a permission error
