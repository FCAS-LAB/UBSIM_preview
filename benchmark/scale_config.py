"""Shared scale derivation for communication benchmarks."""

from __future__ import annotations


def validate_hosts(hosts: int) -> int:
    if hosts < 2 or hosts & (hosts - 1):
        raise ValueError(f"hosts must be a power of two >= 2, got {hosts}")
    return hosts


def phase_count(operation: str, hosts: int) -> int:
    validate_hosts(hosts)
    if operation == "allreduce":
        return hosts.bit_length() - 1
    return hosts - 1


def mailbox_bytes(hosts: int, page_size: int = 0x1000) -> int:
    validate_hosts(hosts)
    if page_size <= 0 or page_size & (page_size - 1):
        raise ValueError(f"page_size must be a positive power of two, got {page_size}")
    return hosts * hosts * page_size


def collective_page_size(hosts: int, override: int | None = None) -> int:
    """Return the smallest supported page for collective records and doorbells."""
    validate_hosts(hosts)
    if override is not None:
        if override < 0x1000 or override & (override - 1):
            raise ValueError(f"page_size must be a power of two >= 0x1000, got {override}")
        return override
    required = 0x800 + (hosts - 1) * 64
    page_size = 0x1000
    while page_size < required:
        page_size *= 2
    return page_size


def event_alias_vaddr(mailbox_vaddr: int, mailbox_size: int, page_size: int = 0x1000) -> int:
    end = mailbox_vaddr + mailbox_size + page_size
    legacy_alias = 0x71000000
    if legacy_alias >= end:
        return legacy_alias
    return (end + page_size - 1) & ~(page_size - 1)


def moe_experts(hosts: int) -> int:
    validate_hosts(hosts)
    return hosts


def moe_tokens(hosts: int, tokens_per_host: int = 4) -> int:
    validate_hosts(hosts)
    if tokens_per_host <= 0:
        raise ValueError("tokens_per_host must be positive")
    return hosts * tokens_per_host
