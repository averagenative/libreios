# gtk-platform

## ADDED Requirements

### Requirement: Clipboard

Text, images and files SHALL be copied and pasted between a GTK app and other apps. The app SHALL NOT read the clipboard until the person pastes.

#### Scenario: Copy out

- **WHEN** the person copies text in the GTK app
- **THEN** another app can paste it

#### Scenario: Start

- **WHEN** the app starts while the clipboard has text of another app
- **THEN** iOS shows no paste message

### Requirement: Open and save files

GTK's file dialogs SHALL show the iOS file picker, for one file, several files, or a folder.

#### Scenario: Open

- **WHEN** the person picks a file
- **THEN** the program can read it through the `GFile` that it gets

#### Scenario: Save

- **WHEN** the person picks a name and a folder, and the program writes
- **THEN** the Files app shows the file with that content

#### Scenario: Cancel

- **WHEN** the person closes the picker
- **THEN** the program gets the dismissed error of GTK

### Requirement: Photos

A file dialog for images only SHALL offer the photo library, with no permission question.

#### Scenario: Pick a photo

- **WHEN** the person picks one photo
- **THEN** the program can read that photo and no other

### Requirement: Links

Opening a web or mail address SHALL hand it to iOS.

#### Scenario: Web link

- **WHEN** the person taps a link button
- **THEN** the browser opens the address

#### Scenario: Unknown kind

- **WHEN** no app can open the address
- **THEN** the program gets an error

### Requirement: Local notifications

A `GNotification` SHALL appear as an iOS notification, and a tap on it SHALL run its action. iOS SHALL ask the person at the first notification and not at the start.

#### Scenario: Tap

- **WHEN** the person taps a notification of the app
- **THEN** the app opens and the default action runs

#### Scenario: Refused

- **WHEN** the person refuses notifications
- **THEN** the program runs on, and the log says that none was shown

### Requirement: Secure connections

GIO SHALL make TLS connections with checked certificates, with the same call as in web apps.

#### Scenario: Wrong certificate

- **WHEN** a server has a certificate that nobody trusted signed
- **THEN** the connection fails

### Requirement: Drag and drop

Text, images and files SHALL be dragged within an app, and between apps where iOS allows it.

#### Scenario: Drop a file

- **WHEN** the person drags a file from the Files app into a widget that takes files
- **THEN** the program can read the file

### Requirement: Printing

GTK's print dialog SHALL show the one of iOS.

#### Scenario: Print a page

- **WHEN** the program prints a page and the person picks a printer
- **THEN** the page is printed as GTK drew it

### Requirement: Push notifications

A project that turns on push SHALL get the device token and each message in the program. A project that does not SHALL NOT have the entitlement.

#### Scenario: Token

- **WHEN** the person allows notifications in an app with push
- **THEN** the program gets the token, and it is not written to the log

### Requirement: Time zone

The local time of GLib SHALL be the local time of the phone.

#### Scenario: Phone outside UTC

- **WHEN** the phone is set to a time zone that is not UTC, and the program asks GLib for the local time
- **THEN** the program gets the time that the phone shows

### Requirement: A secret behind Face ID

A program SHALL be able to seal a small secret with a key of the phone that opens only after Face ID, Touch ID or the passcode.

#### Scenario: Opening

- **WHEN** the program opens a sealed secret and the person is recognised
- **THEN** the program gets the secret

#### Scenario: Refused

- **WHEN** the person closes the question
- **THEN** the program gets an error that says so, and not the secret

#### Scenario: Damaged

- **WHEN** the sealed bytes were changed
- **THEN** the program gets an error that differs from that of a lost key

### Requirement: Permissions

A program SHALL ask iOS only for the permissions that its project file names.

#### Scenario: Not in the project file

- **WHEN** the program asks for the camera and the project file does not name it
- **THEN** the program gets an error, and the app does not end
