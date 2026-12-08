---
name: security-review
description: Check a change for the common ways software gets broken into
category: Security
---

# Security review

Use this on code that takes input, handles secrets, checks permissions, or talks to a network.

Check each of these and report what you find with file and line:
- Input: is every external value validated? SQL, shell, path, and HTML built from input?
- Authentication and authorization: can a user reach or change what belongs to another?
- Secrets: keys or tokens in code, logs, error messages, or version control?
- Data: personal data stored or sent without need? Encrypted in transit and at rest?
- Dependencies: new packages, their maintenance, known advisories?
- Files and processes: path traversal, unsafe deserialization, commands built from strings?
- Failure: does an error fail closed, or leave the door open?

For each finding give the attack in one sentence, the impact, and the fix.
Never print a secret you find: name the file and line only.
