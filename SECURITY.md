# Who is trusted with what

Rookery is a hobby system. This page says what it promises, so that a broken promise is a bug. The last column names the test in `tools/test.py`.

| Who | Trust |
| --- | --- |
| You, at the keyboard | Everything |
| The kernel | Everything. It is one program; a bug in it can do anything |
| rook, warden, scribe, smith | Only what `tool()` allows each of them |
| Standing agents | Read, write and tell. Nobody may be watching, so nothing that needs a yes |
| Claude's replies | Not trusted. A reply can ask for actions, and they pass the same gate |
| Programs | Not trusted |
| The contents of files, and disks | Not trusted |

## Agents

| Promise | Test |
| --- | --- |
| Deleting a file, or replacing text you already have, asks first. No answer leaves your text in place | `delete`, `words` |
| A sentence that asks for nothing changes nothing | `inert` |
| Standing agents can't delete, start programs, make agents, or overwrite a file somebody else wrote | `agents` |
| Everything is in the journal, and changes to files can be undone | `undo` |

## Claude

| Promise | Test |
| --- | --- |
| An action counts only with a code made new for each conversation. A file or message that Claude quotes can't contain it | `quoted` |
| Only you and rook can write `memory.txt`, which is part of every request | `programs` |

This stops quoted text from acting by accident or on purpose. It can't stop Claude from being persuaded by what it reads. That is why deleting and replacing still ask you, and why the rest can be undone.

## Programs

| Promise | Test |
| --- | --- |
| A program can't reach the kernel's memory or another program's | `isolation` |
| It may use files named after itself, such as `snake-best.txt`. For any other it asks once per file, and always for writing a program | `programs` |
| Its writes are in the journal and can be undone | `undo` |
| It sees the keyboard only while its window has it | `programs` |
| It can't take the name of an agent or a command, and its messages are labelled "program" | `names`, `programs` |
| It asks before using Claude, and gets 10 questions a minute | `quoted` |
| It can't use up the kernel's memory or the processor | `memory`, `no_crash`, `responsive`, `warden` |

A program can still show a window that looks like something it is not.

## Disks and the link

| Promise | Test |
| --- | --- |
| A disk that holds something else is not written to without a yes | `foreign_disk` |
| Damaged saves are kept until you decide, and no contents of a disk stop the kernel | `damage` |
| Lost or damaged messages are sent again, and a silent host counts as gone | `link` |

The host is trusted: whatever is at the other end of the serial line can type as you.

## Known gaps

- Pages can't be marked as data only. That needs PAE paging, which this kernel doesn't use.
- There is no login and nothing is encrypted. Whoever has the disk has the files.
