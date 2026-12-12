#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Offline specification model, NOT a provider, driver or firmware admission gate.

Every proof is a synthetic test input. No Windows API or hardware is touched.
"""
from dataclasses import dataclass, fields, replace
from enum import Enum, auto
import unittest


@dataclass(frozen=True)
class Contract:
    version: int = 1
    requester_mappings: bool = False
    exclusive_lease: bool = False
    irq_rundown: bool = False
    retirement: bool = False
    loss_lifetime: bool = False

    def supports_model(self):
        return self.version == 2 and all((self.requester_mappings,
            self.exclusive_lease, self.irq_rundown, self.retirement,
            self.loss_lifetime))


@dataclass(frozen=True)
class Identity:
    requester: str
    parent_epoch: int
    stream: int
    lease_generation: int
    mapping_generation: int


@dataclass(frozen=True)
class Proof:
    identity: Identity
    callbacks_drained: bool = False
    new_dma_blocked: bool = False
    reads_resolved: bool = False
    posted_writes_resolved: bool = False
    original_mapping_held: bool = False
    release_boundary: bool = False
    covers_bar_loss: bool = False


class Phase(Enum):
    PRIVATE = auto()
    EXPOSED = auto()
    REVOKED = auto()
    RELEASED = auto()


class Lease:
    def __init__(self, contract, identity):
        if not contract.supports_model():
            raise ValueError('incomplete provider contract')
        self.identity = identity
        self.phase = Phase.PRIVATE
        self.ever_exposed = False
        self.bar_lost = False

    def expose(self, identity):
        # Publishing a BDL address is exposure, even before RUN is set.
        if identity != self.identity or self.phase is not Phase.PRIVATE:
            return False
        self.ever_exposed = True
        self.phase = Phase.EXPOSED
        return True

    def revoke(self, identity, *, bar_lost=False):
        if identity != self.identity or self.phase is Phase.RELEASED:
            return False
        self.bar_lost |= bar_lost
        self.phase = Phase.REVOKED
        return True

    def release(self, proof):
        if (self.phase is not Phase.REVOKED or proof.identity != self.identity
                or not proof.callbacks_drained):
            return False
        if self.ever_exposed and not all((proof.new_dma_blocked,
                proof.reads_resolved, proof.posted_writes_resolved,
                proof.original_mapping_held, proof.release_boundary,
                not self.bar_lost or proof.covers_bar_loss)):
            return False
        self.phase = Phase.RELEASED
        return True


class ContractTests(unittest.TestCase):
    def setUp(self):
        self.contract = Contract(2, True, True, True, True, True)
        self.identity = Identity('synthetic-pci-requester', 1, 7, 2, 3)
        self.proof = Proof(self.identity, True, True, True, True, True, True, True)

    def lease(self):
        return Lease(self.contract, self.identity)

    def exposed(self, *, bar_lost=False):
        lease = self.lease()
        self.assertTrue(lease.expose(self.identity))
        self.assertTrue(lease.revoke(self.identity, bar_lost=bar_lost))
        return lease

    def test_v1_is_rejected(self):
        with self.assertRaises(ValueError):
            Lease(Contract(), self.identity)

    def test_missing_capabilities(self):
        for field in fields(self.contract)[1:]:
            with self.subTest(field=field.name), self.assertRaises(ValueError):
                Lease(replace(self.contract, **{field.name: False}), self.identity)

    def test_unknown_version_is_rejected(self):
        with self.assertRaises(ValueError):
            Lease(replace(self.contract, version=3), self.identity)

    def test_each_retirement_obligation_is_required(self):
        for field in fields(self.proof)[1:]:
            with self.subTest(field=field.name):
                lease = self.exposed(bar_lost=True)
                self.assertFalse(lease.release(replace(self.proof, **{field.name: False})))
                self.assertIs(lease.phase, Phase.REVOKED)

    def test_each_identity_component_is_required(self):
        for field in fields(self.identity):
            with self.subTest(field=field.name):
                value = getattr(self.identity, field.name)
                stale = replace(self.identity, **{field.name: value + 1 if isinstance(value, int) else 'other'})
                lease = self.lease()
                self.assertFalse(lease.expose(stale))
                self.assertTrue(lease.expose(self.identity))
                self.assertFalse(lease.revoke(stale))
                self.assertTrue(lease.revoke(self.identity))
                self.assertFalse(lease.release(replace(self.proof, identity=stale)))

    def test_publication_without_run_still_needs_retirement(self):
        lease = self.exposed()
        self.assertFalse(lease.release(Proof(self.identity, callbacks_drained=True)))

    def test_private_failure_does_not_need_dma_retirement(self):
        lease = self.lease()
        self.assertTrue(lease.revoke(self.identity))
        self.assertFalse(lease.release(Proof(self.identity)))
        self.assertTrue(lease.release(Proof(self.identity, callbacks_drained=True)))

    def test_bar_loss_is_sticky(self):
        lease = self.exposed(bar_lost=True)
        self.assertTrue(lease.revoke(self.identity, bar_lost=False))
        self.assertFalse(lease.release(replace(self.proof, covers_bar_loss=False)))

    def test_order_and_single_release(self):
        lease = self.lease()
        self.assertFalse(lease.release(self.proof))
        self.assertTrue(lease.expose(self.identity))
        self.assertFalse(lease.release(self.proof))
        self.assertTrue(lease.revoke(self.identity))
        self.assertFalse(lease.expose(self.identity))
        self.assertTrue(lease.release(self.proof))
        self.assertFalse(lease.release(self.proof))
        self.assertFalse(lease.revoke(self.identity))

    def test_live_bar_case_still_requires_read_and_write_resolution(self):
        lease = self.exposed()
        self.assertFalse(lease.release(replace(self.proof, posted_writes_resolved=False)))
        self.assertFalse(lease.release(replace(self.proof, reads_resolved=False)))
        self.assertTrue(lease.release(replace(self.proof, covers_bar_loss=False)))


if __name__ == '__main__':
    unittest.main()
