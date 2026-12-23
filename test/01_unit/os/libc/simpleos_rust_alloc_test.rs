// The allocator of the Rust standard library port (port/rust), on the host, on
// top of libc/simpleos_malloc.c. SIMPLEOS_ALLOC_RS names the file under test.
#![allow(dead_code)]
mod alloc {
    pub use std::alloc::{GlobalAlloc, Layout};
    pub struct System;
}
mod cmp { pub use core::cmp::min; }
mod port { include!(env!("SIMPLEOS_ALLOC_RS")); }
use alloc::{GlobalAlloc, Layout, System};

fn main() {
    for shift in 0..14 {
        for size in [1usize, 3, 8, 24, 100, 5000] {
            let layout = Layout::from_size_align(size, 1 << shift).unwrap();
            unsafe {
                let p = System.alloc_zeroed(layout);
                assert!(!p.is_null() && p as usize % layout.align() == 0);
                assert!((0..size).all(|i| *p.add(i) == 0));
                p.write_bytes(7, size);
                let q = System.realloc(p, layout, size * 3);
                assert!(!q.is_null() && q as usize % layout.align() == 0);
                assert!((0..size).all(|i| *q.add(i) == 7));
                System.dealloc(q, Layout::from_size_align(size * 3, 1 << shift).unwrap());
            }
        }
    }
}
