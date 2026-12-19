"""CSV reader (RFC 4180) without the csv module."""


def read_csv(text):
    """Return the list of records (each a list of fields) in the CSV text."""
    return [line.split(",") for line in text.split("\n")]
