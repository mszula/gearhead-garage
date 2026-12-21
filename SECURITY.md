# Security

The game reads files it did not make (the CD's cabinet, the game's archives, saved mechanics, pictures), and
the browser version fetches them over the network. A crafted file that makes it crash, write outside its own
folders or run code is a security problem.

Please report one privately with **Report a vulnerability** on the repository's
[Security page](https://github.com/mszula/gearhead-garage/security), not in a public issue. Describe the
version, the platform and how to reproduce it; attach the crafted file, but no files of the game itself.

This is a spare-time project, so there is no guaranteed response time. Fixes go into `main` and the next
release, and only the latest release is supported.
