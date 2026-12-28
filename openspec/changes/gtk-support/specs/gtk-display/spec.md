# gtk-display

## ADDED Requirements

### Requirement: Window on the screen

The program's front window SHALL fill the screen. Dialogs and popovers SHALL appear above it at the place that GTK asks for, moved if needed to stay on the screen.

#### Scenario: Menu at the edge

- **WHEN** a menu opens from a button in the lower right corner
- **THEN** the whole menu is on the screen

#### Scenario: Second window

- **WHEN** the program opens a modal window and closes it
- **THEN** the first window is in front again and takes input

### Requirement: Sharp drawing

Text and drawings SHALL use every pixel of the screen.

#### Scenario: Text on a 3x screen

- **WHEN** a label is shown on an iPhone with scale 3
- **THEN** its letters are drawn at three pixels for each point

### Requirement: Screen edges

Controls and text SHALL stay clear of the camera, the rounded corners and the home indicator, and the window's background SHALL fill the whole screen. The clock and battery SHALL stay readable.

#### Scenario: Header bar

- **WHEN** an app with a header bar runs on an iPhone with a Dynamic Island
- **THEN** the buttons of the bar are below the island and there is no empty band of another colour

### Requirement: Rotation

The window SHALL take the new size when the phone turns, unless the project file fixes the direction.

#### Scenario: Turn

- **WHEN** the person turns the phone
- **THEN** the layout has the new width and height, and nothing is stretched after the turn

### Requirement: Text and fonts

Text SHALL be drawn in every script that the iPhone has a font for, and in colour for emoji.

#### Scenario: Mixed text

- **WHEN** a label has Latin, Arabic, Chinese and an emoji
- **THEN** no character is an empty box

### Requirement: Settings of the iPhone

GTK's settings SHALL follow dark mode, reduced motion and the direction of the language, also while the app runs.

#### Scenario: Dark mode

- **WHEN** the person turns on dark mode while the app is open
- **THEN** an app that allows it turns dark without a new start

### Requirement: Smooth drawing

Scrolling a list of 1,000 rows on a real iPhone SHALL reach at least 60 frames per second once GPU drawing is in place. When GPU drawing cannot start, the app SHALL draw without it.

#### Scenario: Scroll

- **WHEN** the person flicks the demo's long list on a supported iPhone
- **THEN** at least 95% of the frames are ready within 16.7 ms

#### Scenario: No GPU drawing

- **WHEN** the GPU renderer cannot start
- **THEN** the app still works and the log says why

### Requirement: Several windows on an iPad

When the project file allows it, each main window of the program SHALL have its own iPad window.

#### Scenario: Two windows

- **WHEN** the program opens a second main window on an iPad
- **THEN** both can be seen side by side, and closing one leaves the other
