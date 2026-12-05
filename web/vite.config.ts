import { defineConfig } from 'vite';

// Served from https://<user>.github.io/imp-daw/ on GitHub Pages
export default defineConfig ({
  base: './',
  test: { environment: 'jsdom' },
} as any);
