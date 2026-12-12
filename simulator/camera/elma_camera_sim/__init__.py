"""Head-mounted camera simulator for the Elma harvesting watch.

Talks to the watch ONLY through the documented HTTP API. It never computes
PICK/SKIP itself: every decision shown here is the watch's network response.
"""

__version__ = "1.0.0"
