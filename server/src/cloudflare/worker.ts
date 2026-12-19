import { createStore, handleRequest } from "../core/api";

const store = createStore();

export default {
  async fetch(req: Request): Promise<Response> {
    return handleRequest(req, store);
  },
};
