# Protocol

RFB 3.3, 3.7 and 3.8 ([RFC 6143](https://www.rfc-editor.org/rfc/rfc6143)) with the encodings Raw and Hextile and the pseudo encodings Cursor and DesktopSize. All true color formats with 8, 16 and 32 bits per pixel are supported, but no color maps. Only the 16x16 tiles that have really changed are sent.

The client requests RGB565 and supports Raw, Hextile and DesktopSize; servers with TLS based security types only are not supported.

The server announces RGB565. `gvnccapture` 1.3.1 stores distorted pictures for all servers with 16 bits per pixel: this is an issue of that tool.
