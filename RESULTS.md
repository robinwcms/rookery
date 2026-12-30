# Measured results

Written by `make results` on 30 December 2026: QEMU without hardware acceleration, x86_64 host, 128 MB.

| | |
| --- | --- |
| Kernel | 1.32 MB, everything included |
| From kernel start to ready | 70 ms (median of 5) |
| Understanding a sentence on the machine | 3.9 ms (median of 4) |
| Answer to a sum, nothing else running | 30 ms (slowest of 20: 31 ms) |
| The same, with a program that draws without a pause | 30 ms (slowest of 20: 31 ms) |

## The on-device model

"Unseen" is 60 requests written before the first model was finished and never trained on. It is a small set, written by the same
author as the training data, so expect less from people who word things differently.

```
missed: can you bring snake up again                            fix_app at 66%, should be open_app
  missed: I've had enough of snake, close it                      other at 94%, should be close_app
  missed: what's in my folder                                     other at 45%, should be list_files
  missed: make breakout harder after each level                   slow_app at 18%, should be other

set             commands   details   wrong and sure of it
development     140/144   100/102               0
unseen           56/60     42/43                1

per command, both sets:
  open_app         7/9   close_app        6/7   list_files       6/7   read_file        9/9 
  write_file      10/10  append_file      7/7   delete_file      7/7   rename_file      5/5 
  search_files     9/9   list_processes   7/7   system_status    7/7   undo             6/7 
  remind           9/9   create_agent     7/7   remove_agent     4/4   set_sky          7/7 
  show_journal     6/7   help             5/5   greet            4/4   calc             8/8 
  time             4/4   fix_app          4/4   make_app         7/7   other           31/33
  about            4/4   thanks           4/4   boost_app        3/3   slow_app         3/3 

sentences that ask for nothing: the model alone would act on 1 of 40, with the rules 0
```
