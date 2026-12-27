// Worker entry point. All logic lives in app.js, which the tests
// import with an injected fetch.

import { createWorker } from './app.js';

export default createWorker();
