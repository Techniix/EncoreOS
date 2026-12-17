# guest/

Milestone M5 onward. Native Mac OS code built with Retro68, running inside
Mac OS 9 under the runtime:

- display, input and 9P drivers, extending elliotnunn/classicvirtio;
- a virtio-blk disk driver;
- a Sound Manager output component over virtio-snd;
- an Open Transport driver over virtio-net;
- OpenGL, RAVE, Glide and DrawSprocket shim libraries that forward to the
  host GPU.
