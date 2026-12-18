#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "sync_core.h"
using namespace tabletop;
struct Node; struct Net { std::vector<Node*> nodes; int dropPct = 0; };
struct Node {
  Net *net; Match m; LifeSyncCore *core; std::vector<std::vector<uint8_t>> inbox; uint32_t id;
  static void tx(void *c, const uint8_t *d, size_t n);
};
void Node::tx(void *c, const uint8_t *d, size_t n) {
  Node *self = (Node *)c;
  for (Node *o : self->net->nodes) if (o != self && rand() % 100 >= self->net->dropPct) o->inbox.emplace_back(d, d + n);
}
Node *make(Net &net, uint32_t id, uint8_t table = 1) {
  Node *n = new Node{&net, {}, nullptr, {}, id};
  n->m.reset(4, 40);
  n->core = new LifeSyncCore(table, id, Node::tx, n);
  net.nodes.push_back(n);
  return n;
}
void run(Net &net, uint32_t &t, int ms) {
  for (int e = 0; e < ms; e += 10, t += 10)
    for (Node *n : net.nodes) {
      for (auto &p : n->inbox) n->core->receive(p.data(), p.size(), t);
      n->inbox.clear();
      n->core->tick(n->m, t);
    }
}
bool same(Node *a, Node *b) { return memcmp(&a->m, &b->m, sizeof(Match)) == 0; }
int main() {
  printf("Match is %zu bytes in %zu chunks\n", sizeof(Match), LifeSyncCore::CHUNKS);
  uint32_t t = 0; Net net; Node *a = make(net, 100), *b = make(net, 200);
  // boards that have not joined hear each other but share nothing
  a->m.life[0] = 11; run(net, t, 3000);
  assert(a->core->nearby(t) == 1 && a->core->joinedPeers(t) == 0 && b->m.life[0] == 40);
  a->core->join(t); run(net, t, 3000);
  assert(b->m.life[0] == 40 && !a->core->linked(t));      // b has not joined yet, so a is alone
  b->core->join(t); run(net, t, 3000);
  assert(same(a, b) && a->core->linked(t) && a->core->joinedPeers(t) == 1);
  a->m.life[2] -= 5; a->m.damage[1][2][0] = 7; a->m.monarch = 3;   // an edit on A reaches B
  run(net, t, 200); assert(same(a, b) && b->m.life[2] == 35 && b->m.monarch == 3);
  b->m.life[0] += 3; run(net, t, 200); assert(same(a, b) && a->m.life[0] == 43);
  // simultaneous edits: both end up equal, and the higher id wins
  a->m.life[1] = 11; b->m.life[1] = 22; run(net, t, 300); assert(same(a, b) && a->m.life[1] == 22);
  // a lossy link still converges
  net.dropPct = 60; for (int i = 0; i < 6; ++i) { a->m.life[i % 4]--; run(net, t, 20); }
  run(net, t, 20000); assert(same(a, b));
  net.dropPct = 0;
  // a board that reboots with an old save picks up the running game
  Node *c = make(net, 300); c->core->join(t); c->m.reset(4, 20); run(net, t, 3000); assert(same(a, c));
  // a different table code is ignored
  Node *d = make(net, 400, 9); d->core->join(t); d->m.reset(2, 20); run(net, t, 3000); assert(d->m.players == 2);
  // a new game propagates
  c->m.reset(3, 30); run(net, t, 300); assert(same(a, c) && a->m.players == 3 && b->m.life[0] == 30);
  assert(a->core->linked(t));
  // leaving stops the sharing and the count drops
  c->core->join(t); run(net, t, 3000); assert(a->core->joinedPeers(t) == 2);
  b->core->leave(t); run(net, t, 3000); assert(a->core->joinedPeers(t) == 1 && a->core->nearby(t) == 2);
  b->m.life[0] = 5; run(net, t, 3000); assert(a->m.life[0] != 5);
  a->m.life[0] = 17; run(net, t, 500); assert(c->m.life[0] == 17 && b->m.life[0] == 5);
  // a board that starts a new game wins over a longer-running one when they join
  for (int i = 0; i < 30; ++i) { b->m.life[1]++; run(net, t, 20); }
  a->core->leave(t); c->core->leave(t); run(net, t, 100);
  a->core->claim(); a->m.reset(2, 20); run(net, t, 100);
  a->core->join(t); b->core->join(t); run(net, t, 3000);
  assert(same(a, b) && b->m.players == 2);
  printf("sync ok\n");
}
