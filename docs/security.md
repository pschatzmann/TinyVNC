# Security

VNC authentication uses only the first 8 characters of the password and weak encryption, and the session itself (including the keys you type) is not encrypted. Use it only in trusted networks. For the server: without `setPassword()` everybody in the network has access.
