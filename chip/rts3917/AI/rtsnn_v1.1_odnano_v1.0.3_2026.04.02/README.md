# 1. Introduction

The rtsnn library is a neural network library developed by REALTEK.
Odnano is a lightweight object detection algorithm.

# 2. Run Demo Program

Place the \`rtsnn_odnano\` package on the development board:

1. Put libraries like lib/librtsnn.so from the package into /usr/lib directory.
2. Put \`plugin/librtsnn_odnano.so\` etc. into /usr/share/rtsnn plugin directory.
3. Put the demo program from the package into /usr/bin directory.

After the environment is ready, run the demo program as follows.
If targets are detected, the target and coordinates will be printed on the serial port:

```
# example_od odnano /usr/share/rtsnn/rtsnn_odnano.data 256 160

frame 0
od person, prob: 0.56, (95, 0) (192, 191)
od face, prob: 0.33, (149, 0) (180, 50)

frame 1
od person, prob: 0.53, (95, 0) (191, 191)
od face, prob: 0.28, (151, 0) (182, 52)

frame 2
od person, prob: 0.51, (94, 0) (192, 191)
od face, prob: 0.27, (156, 0) (185, 62)
```

*Note*: The pure C version of odtiny does not need a data file;
the second parameter can be any string.

# 3. Development

Refer to \`example_od.c\` to use the odnano library. There are 3 main APIs:
1. rts_nn_init: Initialize network
2. rts_nn_od_run: Execute the network once per frame for object detection
3. rts_nn_release: Release network resources
